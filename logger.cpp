#include "logger.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char *log_level_name(LogLevel level) {
	switch (level) {
	case LogLevel::Debug:
		return "DEBUG";
	case LogLevel::Info:
		return "INFO";
	case LogLevel::Warn:
		return "WARN";
	case LogLevel::Error:
		return "ERROR";
	case LogLevel::Off:
		return "OFF";
	}
	return "UNKNOWN";
}

static LogLevel parse_log_level(const char *value) {
	if (value == NULL || *value == '\0') {
		return LogLevel::Info;
	}
	if (strcasecmp(value, "debug") == 0) {
		return LogLevel::Debug;
	}
	if (strcasecmp(value, "info") == 0) {
		return LogLevel::Info;
	}
	if (strcasecmp(value, "warn") == 0 || strcasecmp(value, "warning") == 0) {
		return LogLevel::Warn;
	}
	if (strcasecmp(value, "error") == 0) {
		return LogLevel::Error;
	}
	if (strcasecmp(value, "off") == 0) {
		return LogLevel::Off;
	}
	return LogLevel::Info;
}

static LogLevel current_log_level() {
	static LogLevel level = parse_log_level(getenv("LOG_LEVEL"));
	return level;
}

static bool log_enabled(LogLevel level) {
	return (int)level >= (int)current_log_level() &&
		   current_log_level() != LogLevel::Off;
}

void log_message(LogLevel level, const char *fmt, ...) {
	if (!log_enabled(level)) {
		return;
	}

	FILE *stream = stdout;
	fprintf(stream, "[%s] ", log_level_name(level));

	va_list ap;
	va_start(ap, fmt);
	vfprintf(stream, fmt, ap);
	va_end(ap);

	fputc('\n', stream);
	fflush(stream);
}

void log_errno(LogLevel level, const char *context) {
	log_message(level, "%s: %s", context, strerror(errno));
}

std::string log_preview_bytes(const std::string &s) {
	static const char hex[] = "0123456789abcdef";
	static const size_t max_preview = 64;

	std::string out;
	size_t limit = s.size() < max_preview ? s.size() : max_preview;
	for (size_t i = 0; i < limit; ++i) {
		unsigned char c = (unsigned char)s[i];
		if (c == '\\') {
			out += "\\\\";
		} else if (c == '\r') {
			out += "\\r";
		} else if (c == '\n') {
			out += "\\n";
		} else if (c == '\t') {
			out += "\\t";
		} else if (isprint(c)) {
			out += (char)c;
		} else {
			out += "\\x";
			out += hex[c >> 4];
			out += hex[c & 0x0f];
		}
	}
	if (s.size() > limit) {
		out += "...";
	}
	return out;
}
