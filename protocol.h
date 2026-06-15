#ifndef PROTOCOL_H
#define PROTOCOL_H

#include "buffer.h"

#include <stddef.h>
#include <stdint.h>

extern const size_t MAX_MSG_SIZE;

bool request_complete(const Buffer *incoming, uint32_t *body_len);

#endif
