#ifndef KV_STORE_H
#define KV_STORE_H

#include "buffer.h"

#include <stdint.h>
#include <string>
#include <vector>

bool out_err(Buffer &out, uint32_t code, const std::string &msg);
bool kv_dispatch(const std::vector<std::string> &cmd, Buffer &out);

bool do_set(const std::vector<std::string> &cmd, Buffer &out);
bool do_get(const std::vector<std::string> &cmd, Buffer &out);
bool do_del(const std::vector<std::string> &cmd, Buffer &out);
bool do_keys(const std::vector<std::string> &cmd, Buffer &out);
bool do_zadd(const std::vector<std::string> &cmd, Buffer &out);
bool do_zscore(const std::vector<std::string> &cmd, Buffer &out);
bool do_zrem(const std::vector<std::string> &cmd, Buffer &out);
bool do_zquery(const std::vector<std::string> &cmd, Buffer &out);
bool do_zrank(const std::vector<std::string> &cmd, Buffer &out);
bool do_zcount(const std::vector<std::string> &cmd, Buffer &out);

// Compatibility aliases for the original string-only API.
bool kv_get(const std::vector<std::string> &cmd, Buffer &out);
bool kv_set(const std::vector<std::string> &cmd, Buffer &out);
bool kv_del(const std::vector<std::string> &cmd, Buffer &out);
bool kv_keys(const std::vector<std::string> &cmd, Buffer &out);

#endif
