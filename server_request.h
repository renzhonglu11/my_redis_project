#ifndef SERVER_REQUEST_H
#define SERVER_REQUEST_H

#include "buffer.h"

#include <stdint.h>

#include <string>
#include <vector>

int32_t parse_req(const uint8_t *data, size_t len,
				  std::vector<std::string> &out);
bool do_request(const std::vector<std::string> &cmd, Buffer &out);

#endif
