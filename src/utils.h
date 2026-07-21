#pragma once

#include <stddef.h>
#include <stdint.h>
#include <time.h>

// FNV hash
inline uint64_t str_hash(const uint8_t *data, size_t len) {
	uint32_t h = 0x811C9DC5;
	for (size_t i = 0; i < len; i++) {
		h = (h + data[i]) * 0x01000193;
	}
	return h;
}

// intrusive data structure
#define container_of(ptr, type, member)                                        \
	((type *)((char *)(ptr)-offsetof(type, member)))

inline uint64_t get_monotonic_msec() {
	struct timespec tv = {0, 0};
	clock_gettime(CLOCK_MONOTONIC, &tv);
	return uint64_t(tv.tv_sec) * 1000 + tv.tv_nsec / 1000 / 1000;
}
