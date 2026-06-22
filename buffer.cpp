#include "buffer.h"

#include <string.h>

bool Buffer::resize(size_t len) { return buffer_resize(this, len); }

void buffer_clear(Buffer *buf) {
	buf->data_begin = buf->buffer_begin;
	buf->data_end = buf->buffer_begin;
}

bool buffer_resize(Buffer *buf, size_t len) {
	size_t data_len = buf->size();
	if (len > data_len) {
		return false;
	}

	buf->data_end = buf->data_begin + len;
	if (len == 0) {
		buffer_clear(buf);
	}
	return true;
}

bool buffer_make_room(Buffer *buf, size_t len) {
	if (buf->back_space() >= len) {
		return true;
	}

	size_t data_len = buf->size();
	if (len > SIZE_MAX - data_len) {
		return false;
	}

	if (buf->front_space() + buf->back_space() >= len) {
		memmove(buf->buffer_begin, buf->data_begin, data_len);
		buf->data_begin = buf->buffer_begin;
		buf->data_end = buf->buffer_begin + data_len;
		return true;
	}

	size_t needed = data_len + len;
	size_t new_cap = buf->capacity() ? buf->capacity() * 2 : 4096;
	if (new_cap < buf->capacity()) {
		return false;
	}
	while (new_cap < needed) {
		if (new_cap > SIZE_MAX / 2) {
			new_cap = needed;
			break;
		}
		new_cap *= 2;
	}

	uint8_t *new_buffer = (uint8_t *)malloc(new_cap);
	if (new_buffer == NULL) {
		return false;
	}
	if (data_len > 0) {
		memcpy(new_buffer, buf->data_begin, data_len);
	}
	free(buf->buffer_begin);

	buf->buffer_begin = new_buffer;
	buf->buffer_end = new_buffer + new_cap;
	buf->data_begin = new_buffer;
	buf->data_end = new_buffer + data_len;
	return true;
}

bool buffer_append(Buffer *buf, const uint8_t *data, size_t len) {
	if (!buffer_make_room(buf, len)) {
		return false;
	}

	if (len > 0) {
		memcpy(buf->data_end, data, len);
	}
	buf->data_end += len;
	return true;
}

void buffer_consume(Buffer *buf, size_t n) {
	if (n > buf->size()) {
		abort();
	}

	buf->data_begin += n;
	if (buf->data_begin == buf->data_end) {
		buffer_clear(buf);
	}
}

// help functions for the serialization
bool buf_append_u8(Buffer &buf, uint8_t data) {
	return buffer_append(&buf, &data, 1);
}
bool buf_append_u32(Buffer &buf, uint32_t data) {
	return buffer_append(&buf, (const uint8_t *)&data, 4);
}
bool buf_append_i64(Buffer &buf, int64_t data) {
	return buffer_append(&buf, (const uint8_t *)&data, 8);
}
bool buf_append_dbl(Buffer &buf, double data) {
	return buffer_append(&buf, (const uint8_t *)&data, 8);
}
