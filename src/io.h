#ifndef IO_H
#define IO_H

#include <stddef.h>
#include <stdint.h>

int32_t read_full(int fd, void *buffer, size_t count);
int32_t write_full(int fd, const void *buffer, size_t count);

#endif
