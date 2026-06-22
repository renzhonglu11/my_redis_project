#ifndef KV_STORE_H
#define KV_STORE_H

#include "buffer.h"

#include <string>
#include <stdint.h>
#include <vector>

bool out_err(Buffer &out, uint32_t code, const std::string &msg);
bool kv_get(std::vector<std::string> &cmd, Buffer &out);
bool kv_set(std::vector<std::string> &cmd, Buffer &out);
bool kv_del(std::vector<std::string> &cmd, Buffer &out);
bool kv_keys(std::vector<std::string> &cmd, Buffer &out);

#endif
