#ifndef SERVER_REQUEST_H
#define SERVER_REQUEST_H

#include "buffer.h"

#include <stdint.h>

#include <string>
#include <vector>

// Response::status
enum {
	RES_OK = 0,
	RES_ERR = 1, // error
	RES_NX = 2,	 // key not found
};

// +--------+---------+
// | status | data... |
// +--------+---------+
struct Response {
	uint32_t status = 0;
	std::vector<uint8_t> data;
};

int32_t parse_req(const uint8_t *data, size_t len,
				  std::vector<std::string> &out);
void do_request(std::vector<std::string> &cmd, Response &out);
bool make_response(const Response &res, Buffer *out);

#endif
