#include "server_request.h"

#include "kv_store.h"
#include "logger.h"
#include "protocol.h"

#include <arpa/inet.h>
#include <string.h>

static const size_t k_max_args = 200 * 1000;
static const uint32_t ERR_UNKNOWN = 1;

static bool read_str(const uint8_t *&cur, const uint8_t *end, size_t n,
					 std::string &out) {
	if (cur + n > end) {
		return false;
	}
	out.assign(cur, cur + n);
	cur += n;
	return true;
}

static bool read_u32(const uint8_t *&cur, const uint8_t *end, uint32_t &out) {
	if (cur + 4 > end) {
		return false;
	}
	memcpy(&out, cur, 4);
	out = ntohl(out);
	cur += 4;
	return true;
}

int32_t parse_req(const uint8_t *data, size_t len,
				  std::vector<std::string> &out) {
	const uint8_t *end = data + len;
	std::vector<std::string> parsed;

	uint32_t nstr = 0;
	if (!read_u32(data, end, nstr)) {
		log_message(LogLevel::Warn,
					"request parse failed: missing nstr body_len=%zu", len);
		return -1;
	}

	if (nstr > k_max_args) {
		log_message(LogLevel::Warn,
					"request parse failed: too many args nstr=%u max=%zu", nstr,
					k_max_args);
		return -1;
	}

	log_message(LogLevel::Debug, "request parse start: body_len=%zu nstr=%u",
				len, nstr);

	while (parsed.size() < nstr) {
		uint32_t arg_len = 0;
		if (!read_u32(data, end, arg_len)) {
			log_message(LogLevel::Warn,
						"request parse failed: missing arg length index=%zu "
						"remaining=%zu",
						parsed.size() + 1, (size_t)(end - data));
			return -1;
		}
		log_message(LogLevel::Debug, "request arg length: index=%zu len=%u",
					parsed.size() + 1, arg_len);

		parsed.push_back(std::string());
		if (!read_str(data, end, arg_len, parsed.back())) {
			log_message(LogLevel::Warn,
						"request parse failed: truncated arg index=%zu "
						"expected=%u remaining=%zu",
						parsed.size(), arg_len, (size_t)(end - data));
			return -1;
		}
		std::string preview = log_preview_bytes(parsed.back());
		log_message(LogLevel::Debug,
					"request arg parsed: index=%zu len=%zu value=\"%s\"",
					parsed.size(), parsed.back().size(), preview.c_str());
	}

	if (data != end) {
		size_t rem = (size_t)(end - data);
		log_message(LogLevel::Warn,
					"request parse failed: trailing bytes remaining=%zu", rem);
		return -1;
	}

	out.swap(parsed);
	log_message(LogLevel::Debug, "request parse complete: args=%u", nstr);
	return 0;
}

bool do_request(std::vector<std::string> &cmd, Buffer &out) {
	if (cmd.size() == 2 && cmd[0] == "get") {
		return kv_get(cmd, out);
	} else if (cmd.size() == 3 && cmd[0] == "set") {
		return kv_set(cmd, out);
	} else if (cmd.size() == 2 && cmd[0] == "del") {
		return kv_del(cmd, out);
	} else if (cmd.size() == 1 && cmd[0] == "keys") {
		return kv_keys(cmd, out);
	} else {
		log_message(LogLevel::Info, "unrecognized command: argc=%zu",
					cmd.size());
		return out_err(out, ERR_UNKNOWN, "ERR unrecognized command");
	}
}
