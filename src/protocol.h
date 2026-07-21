#ifndef PROTOCOL_H
#define PROTOCOL_H

#include "buffer.h"

#include <stddef.h>
#include <stdint.h>

extern const size_t MAX_MSG_SIZE;

enum {
	TAG_NIL = 0, // nil
	TAG_ERR = 1, // error code + msg
	TAG_STR = 2, // string
	TAG_INT = 3, // int64
	TAG_DBL = 4, // double
	TAG_ARR = 5, // array
};

bool request_complete(const Buffer *incoming, uint32_t *body_len);

#endif
