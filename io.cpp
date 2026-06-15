#include "io.h"

#include <errno.h>
#include <unistd.h>

int32_t read_full(int fd, void *buffer, size_t count) {
	size_t total_read = 0;
	while (total_read < count) {
		ssize_t bytes_read =
			read(fd, (char *)buffer + total_read, count - total_read);
		if (bytes_read == 0) {
			break;
		}
		if (bytes_read == -1) {
			if (errno == EINTR) {
				continue;
			}
			return -1;
		}
		total_read += (size_t)bytes_read;
	}
	return (int32_t)total_read;
}

int32_t write_full(int fd, const void *buffer, size_t count) {
	size_t total_written = 0;
	while (total_written < count) {
		ssize_t bytes_written = write(fd, (const char *)buffer + total_written,
									  count - total_written);
		if (bytes_written == -1) {
			if (errno == EINTR) {
				continue;
			}
			return -1;
		}
		total_written += (size_t)bytes_written;
	}
	return (int32_t)total_written;
}
