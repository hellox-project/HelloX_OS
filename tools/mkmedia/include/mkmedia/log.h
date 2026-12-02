// mkmedia - simple logging.
#pragma once
#include <string>

namespace mkmedia {
void log_info(const char* fmt, ...);
void log_warn(const char* fmt, ...);
void log_error(const char* fmt, ...);
void log_set_file(const std::string& path);
}  // namespace mkmedia
