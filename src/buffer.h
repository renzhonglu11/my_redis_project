#ifndef BUFFER_H
#define BUFFER_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include <cassert>

struct Buffer {
	uint8_t *buffer_begin = NULL;
	uint8_t *buffer_end = NULL;
	uint8_t *data_begin = NULL;
	uint8_t *data_end = NULL;

	Buffer() = default;
	Buffer(const Buffer &) = delete;
	Buffer &operator=(const Buffer &) = delete;

	~Buffer() { free(buffer_begin); }

	size_t size() const {
		return data_begin == NULL ? 0 : (size_t)(data_end - data_begin);
	}

	size_t capacity() const {
		return buffer_begin == NULL ? 0 : (size_t)(buffer_end - buffer_begin);
	}

	size_t front_space() const {
		return buffer_begin == NULL ? 0 : (size_t)(data_begin - buffer_begin);
	}

	size_t back_space() const {
		return buffer_begin == NULL ? 0 : (size_t)(buffer_end - data_end);
	}

	bool empty() const { return size() == 0; }

	uint8_t &operator[](size_t index) {
		assert(index < size());
		return data_begin[index];
	}

	const uint8_t &operator[](size_t index) const {
		assert(index < size());
		return data_begin[index];
	}

	bool resize(size_t len);

	uint8_t *bytes() { return data_begin; }

	const uint8_t *bytes() const { return data_begin; }
};

void buffer_clear(Buffer *buf);
bool buffer_resize(Buffer *buf, size_t len);
bool buffer_make_room(Buffer *buf, size_t len);
bool buffer_append(Buffer *buf, const uint8_t *data, size_t len);
void buffer_consume(Buffer *buf, size_t n);

// helpers for serializing primitive types
bool buf_append_u8(Buffer &buf, uint8_t data);
bool buf_append_u32(Buffer &buf, uint32_t data);
bool buf_append_i64(Buffer &buf, int64_t data);
bool buf_append_dbl(Buffer &buf, double data);

#endif
