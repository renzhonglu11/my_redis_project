#include "server_request.h"

#include "logger.h"

#include <arpa/inet.h>
#include <map>
#include <string.h>

static const size_t k_max_args = 200 * 1000;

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

static std::map<std::string, std::string> g_data;

void do_request(std::vector<std::string> &cmd, Response &out) {
	if (cmd.size() == 2 && cmd[0] == "get") {
		auto it = g_data.find(cmd[1]);
		if (it == g_data.end()) {
			out.status = RES_NX;
			return;
		}

		log_message(LogLevel::Info, "GET %s -> \"%s\"", cmd[1].c_str(),
					log_preview_bytes(it->second).c_str());

		const std::string &val = it->second;
		out.data.assign(val.begin(), val.end());
	} else if (cmd.size() == 3 && cmd[0] == "set") {
		log_message(LogLevel::Info, "SET %s -> \"%s\"", cmd[1].c_str(),
					log_preview_bytes(cmd[2]).c_str());
		g_data[cmd[1]].swap(cmd[2]);
	} else if (cmd.size() == 2 && cmd[0] == "del") {
		log_message(LogLevel::Info, "DEL %s", cmd[1].c_str());
		g_data.erase(cmd[1]);
	} else {
		out.status = RES_ERR;
		log_message(LogLevel::Info, "unrecognized command: argc=%zu",
					cmd.size());
	}
}

bool make_response(const Response &res, Buffer *out) {
	uint32_t resp_len = 4 + (uint32_t)res.data.size();
	uint32_t resp_net_len = htonl(resp_len);
	uint32_t status_net = htonl(res.status);

	return buffer_append(out, (const uint8_t *)&resp_net_len, 4) &&
		   buffer_append(out, (const uint8_t *)&status_net, 4) &&
		   buffer_append(out, res.data.data(), res.data.size());
}
