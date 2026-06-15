#include "connection.h"

#include "io.h"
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

static void handle_write_nonblocking(Conn *conn);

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

	Response response;
	do_request(cmd, response);
	if (!make_response(response, &conn->outgoing)) {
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

static void handle_read_blocking(Conn *conn) {
	std::vector<uint8_t> rbuffer(4);
	int32_t header_read = read_full(conn->fd, rbuffer.data(), 4);
	if (header_read == -1) {
		log_errno(LogLevel::Error, "read header");
		conn->want_close = true;
		return;
	}

	if (header_read != 4) {
		log_message(LogLevel::Warn,
					"client closed before full message header: fd=%d read=%d",
					conn->fd, header_read);
		conn->want_close = true;
		return;
	}

	uint32_t len = 0;
	memcpy(&len, rbuffer.data(), 4);
	len = ntohl(len);

	if (len > MAX_MSG_SIZE) {
		log_message(LogLevel::Warn,
					"request frame too large: body_len=%u max=%zu", len,
					MAX_MSG_SIZE);
		conn->want_close = true;
		return;
	}

	rbuffer.resize(4 + len);
	int32_t body_read = read_full(conn->fd, rbuffer.data() + 4, len);
	if (body_read == -1) {
		log_errno(LogLevel::Error, "read body");
		conn->want_close = true;
		return;
	}

	if (body_read != (int32_t)len) {
		log_message(
			LogLevel::Warn,
			"client closed before full message body: fd=%d expected=%u read=%d",
			conn->fd, len, body_read);
		conn->want_close = true;
		return;
	}

	buffer_clear(&conn->incoming);
	if (!buffer_append(&conn->incoming, rbuffer.data(), rbuffer.size())) {
		conn->want_close = true;
		return;
	}
	process_request(conn, len);
}

static void handle_read_nonblocking(Conn *conn) {
	size_t current_read = 0;
	while (current_read < MAX_READ_PER_CALL) {
		uint8_t buffer[IO_BUFFER_SIZE];
		// read data into a temporary buffer
		ssize_t bytes_read = read(conn->fd, buffer, sizeof(buffer));
		if (bytes_read > 0) {
			if (!buffer_append(&conn->incoming, buffer, (size_t)bytes_read)) {
				conn->want_close = true;
				return;
			}
			process_complete_requests(conn);
			if (conn->want_close) {
				return;
			}
			if (!conn->outgoing.empty()) {
				conn->want_write = true;
				handle_write_nonblocking(conn);
				if (conn->want_close) {
					return;
				}
			}

			current_read += (size_t)bytes_read;
			continue;
		}

		if (bytes_read == 0) {
			conn->want_close = true;
			return;
		}
		if (errno == EINTR) {
			continue;
		}
		if (errno == EAGAIN || errno == EWOULDBLOCK) {
			return;
		}

		log_errno(LogLevel::Error, "read");
		conn->want_close = true;
		return;
	}
}

void handle_read(Conn *conn, IoMode io_mode) {
	if (io_mode == IoMode::NonBlocking) {
		handle_read_nonblocking(conn);
	} else {
		handle_read_blocking(conn);
	}
}

static void handle_write_blocking(Conn *conn) {
	if (conn->outgoing.empty()) {
		conn->want_write = false;
		conn->want_close = true;
		return;
	}

	if (write_full(conn->fd, conn->outgoing.bytes(), conn->outgoing.size()) ==
		-1) {
		log_errno(LogLevel::Error, "write");
		conn->want_close = true;
		return;
	}

	buffer_clear(&conn->outgoing);
	conn->want_write = false;
	conn->want_close = false;
}

static void handle_write_nonblocking(Conn *conn) {
	while (!conn->outgoing.empty()) {
		ssize_t bytes_written =
			write(conn->fd, conn->outgoing.bytes(), conn->outgoing.size());
		if (bytes_written > 0) {
			buffer_consume(&conn->outgoing, (size_t)bytes_written);
			continue;
		}

		if (bytes_written == -1 && errno == EINTR) {
			continue;
		}

		if (bytes_written == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			return;
		}

		log_errno(LogLevel::Error, "write");
		conn->want_close = true;
		return;
	}

	conn->want_write = false;
	conn->want_close = false;
}

void handle_write(Conn *conn, IoMode io_mode) {
	if (io_mode == IoMode::NonBlocking) {
		handle_write_nonblocking(conn);
	} else {
		handle_write_blocking(conn);
	}
}
