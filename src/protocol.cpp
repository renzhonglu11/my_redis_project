#include "protocol.h"

#include "buffer.h"
#include "logger.h"

#include <arpa/inet.h>
#include <string.h>

const size_t MAX_MSG_SIZE = 32 << 20;

bool request_complete(const Buffer *incoming, uint32_t *body_len) {
	if (incoming->size() < 4) {
		return false;
	}

	uint32_t len = 0;
	memcpy(&len, incoming->bytes(), 4);
	len = ntohl(len);

	if (body_len != NULL) {
		*body_len = len;
	}

	if (len > MAX_MSG_SIZE) {
		log_message(LogLevel::Warn,
					"request frame too large: body_len=%u max=%zu", len,
					MAX_MSG_SIZE);
		return true;
	}

	return incoming->size() >= 4 + len;
}
