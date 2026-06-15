#ifndef CONNECTION_H
#define CONNECTION_H

#include "buffer.h"

enum class IoMode {
	Blocking,
	NonBlocking,
};

struct Conn {
	int fd = -1;

	bool want_read = false;
	bool want_write = false;
	bool want_close = false;

	Buffer incoming;
	Buffer outgoing;
};

void handle_read(Conn *conn, IoMode io_mode);
void handle_write(Conn *conn, IoMode io_mode);

#endif
