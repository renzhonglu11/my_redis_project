#include "connection.h"

#include "io.h"
#include "kv_store.h"
#include "logger.h"
#include "protocol.h"
#include "server_request.h"

#include <arpa/inet.h>
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include <string>
#include <vector>

static const size_t IO_BUFFER_SIZE = 16 * 1024;
static const size_t MAX_READ_PER_CALL = 64 * 1024;

static bool handle_write_nonblocking(Conn *conn);

static bool response_begin(Buffer &out, size_t *header) {
	*header = out.size();		   // message header position
	return buf_append_u32(out, 0); // reserve space
}

static size_t response_size(Buffer &out, size_t header) {
	// header + 4 = the start position of the response body
	return out.size() - header - 4;
}

static bool response_end(Buffer &out, size_t header) {
	size_t msg_size = response_size(out, header);
	// body 太大：截断到 header + 4
	if (msg_size > MAX_MSG_SIZE) {
		if (!out.resize(header + 4) || !out_err(out, 1, "response too large")) {
			return false;
		}
		msg_size = response_size(out, header);
		if (msg_size > MAX_MSG_SIZE) {
			return false;
		}
	}
	uint32_t net_msg_size = htonl((uint32_t)msg_size);
	memcpy(out.bytes() + header, &net_msg_size, 4);
	return true;
}

static void process_request(Conn *conn, uint32_t body_len) {
	if (body_len > MAX_MSG_SIZE) {
		conn->want_close = true;
		return;
	}

	std::vector<std::string> cmd;
	if (parse_req(conn->incoming.bytes() + 4, body_len, cmd) != 0) {
		log_message(LogLevel::Warn, "closing client fd=%d: invalid request",
					conn->fd);
		conn->want_close = true;
		return;
	}
	log_message(LogLevel::Info, "request parsed: fd=%d args=%zu body_len=%u",
				conn->fd, cmd.size(), body_len);

	size_t response_header = 0;
	if (!response_begin(conn->outgoing, &response_header) ||
		!do_request(cmd, conn->outgoing) ||
		!response_end(conn->outgoing, response_header)) {
		log_message(LogLevel::Error, "failed to encode response: fd=%d",
					conn->fd);
		conn->want_close = true;
		return;
	}

	conn->want_read = true;
	conn->want_write = true;
}

static void process_complete_requests(Conn *conn) {
	while (true) {
		uint32_t body_len = 0;
		if (!request_complete(&conn->incoming, &body_len)) {
			return;
		}

		if (body_len > MAX_MSG_SIZE) {
			conn->want_close = true;
			return;
		}

		process_request(conn, body_len);
		buffer_consume(&conn->incoming, 4 + body_len);
	}
}

static bool handle_read_blocking(Conn *conn) {
	std::vector<uint8_t> rbuffer(4);
	int32_t header_read = read_full(conn->fd, rbuffer.data(), 4);
	if (header_read == -1) {
		log_errno(LogLevel::Error, "read header");
		conn->want_close = true;
		return false;
	}

	if (header_read != 4) {
		log_message(LogLevel::Warn,
					"client closed before full message header: fd=%d read=%d",
					conn->fd, header_read);
		conn->want_close = true;
		return false;
	}

	uint32_t len = 0;
	memcpy(&len, rbuffer.data(), 4);
	len = ntohl(len);

	if (len > MAX_MSG_SIZE) {
		log_message(LogLevel::Warn,
					"request frame too large: body_len=%u max=%zu", len,
					MAX_MSG_SIZE);
		conn->want_close = true;
		return false;
	}

	rbuffer.resize(4 + len);
	int32_t body_read = read_full(conn->fd, rbuffer.data() + 4, len);
	if (body_read == -1) {
		log_errno(LogLevel::Error, "read body");
		conn->want_close = true;
		return false;
	}

	if (body_read != (int32_t)len) {
		log_message(
			LogLevel::Warn,
			"client closed before full message body: fd=%d expected=%u read=%d",
			conn->fd, len, body_read);
		conn->want_close = true;
		return false;
	}

	buffer_clear(&conn->incoming);
	if (!buffer_append(&conn->incoming, rbuffer.data(), rbuffer.size())) {
		conn->want_close = true;
		return false;
	}
	process_request(conn, len);
	return true;
}

static bool handle_read_nonblocking(Conn *conn) {
	size_t current_read = 0;
	bool made_progress = false;
	while (current_read < MAX_READ_PER_CALL) {
		uint8_t buffer[IO_BUFFER_SIZE];
		// read data into a temporary buffer
		ssize_t bytes_read = read(conn->fd, buffer, sizeof(buffer));
		if (bytes_read > 0) {
			made_progress = true;
			if (!buffer_append(&conn->incoming, buffer, (size_t)bytes_read)) {
				conn->want_close = true;
				return made_progress;
			}
			process_complete_requests(conn);
			if (conn->want_close) {
				return made_progress;
			}
			if (!conn->outgoing.empty()) {
				conn->want_write = true;
				(void)handle_write_nonblocking(conn);
				if (conn->want_close) {
					return made_progress;
				}
			}

			current_read += (size_t)bytes_read;
			continue;
		}

		if (bytes_read == 0) {
			conn->want_close = true;
			return made_progress;
		}
		if (errno == EINTR) {
			continue;
		}
		if (errno == EAGAIN || errno == EWOULDBLOCK) {
			return made_progress;
		}

		log_errno(LogLevel::Error, "read");
		conn->want_close = true;
		return made_progress;
	}
	return made_progress;
}

bool handle_read(Conn *conn, IoMode io_mode) {
	if (io_mode == IoMode::NonBlocking) {
		return handle_read_nonblocking(conn);
	}
	return handle_read_blocking(conn);
}

static bool handle_write_blocking(Conn *conn) {
	if (conn->outgoing.empty()) {
		conn->want_write = false;
		conn->want_close = true;
		return false;
	}

	if (write_full(conn->fd, conn->outgoing.bytes(), conn->outgoing.size()) ==
		-1) {
		log_errno(LogLevel::Error, "write");
		conn->want_close = true;
		return false;
	}

	buffer_clear(&conn->outgoing);
	conn->want_write = false;
	conn->want_close = false;
	return true;
}

static bool handle_write_nonblocking(Conn *conn) {
	bool made_progress = false;
	while (!conn->outgoing.empty()) {
		ssize_t bytes_written =
			write(conn->fd, conn->outgoing.bytes(), conn->outgoing.size());
		if (bytes_written > 0) {
			made_progress = true;
			buffer_consume(&conn->outgoing, (size_t)bytes_written);
			continue;
		}

		if (bytes_written == -1 && errno == EINTR) {
			continue;
		}

		if (bytes_written == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			return made_progress;
		}

		log_errno(LogLevel::Error, "write");
		conn->want_close = true;
		return made_progress;
	}

	conn->want_write = false;
	conn->want_close = false;
	return made_progress;
}

bool handle_write(Conn *conn, IoMode io_mode) {
	if (io_mode == IoMode::NonBlocking) {
		return handle_write_nonblocking(conn);
	}
	return handle_write_blocking(conn);
}
