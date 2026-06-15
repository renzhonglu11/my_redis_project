#ifndef LOGGER_H
#define LOGGER_H

#include <string>

enum class LogLevel {
	Debug = 0,
	Info = 1,
	Warn = 2,
	Error = 3,
	Off = 4,
};

void log_message(LogLevel level, const char *fmt, ...);
void log_errno(LogLevel level, const char *context);
std::string log_preview_bytes(const std::string &s);

#endif
