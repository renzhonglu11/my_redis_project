#ifndef CONNECTION_H
#define CONNECTION_H

#include "buffer.h"
#include "list.h"
#include <cstdint>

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

	// timer
	uint64_t last_active_ms = 0;
	DList idle_node; // for idle list
};

// Return true when at least one byte was transferred.
bool handle_read(Conn *conn, IoMode io_mode);
bool handle_write(Conn *conn, IoMode io_mode);

#endif
