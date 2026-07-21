#ifndef SERVER_DATA_H
#define SERVER_DATA_H

#include "connection.h"
#include "hashtable.h"
#include "list.h"

#include <vector>

struct ServerData {
	HMap db;
	std::vector<Conn *> fd2conn;
	DList idle_list;

	ServerData() { dlist_init(&idle_list); }
};

extern ServerData g_data;

#endif
