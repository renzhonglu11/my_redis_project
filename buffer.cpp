#include "buffer.h"

#include <string.h>

void buffer_clear(Buffer *buf) {
	buf->data_begin = buf->buffer_begin;
	buf->data_end = buf->buffer_begin;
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
