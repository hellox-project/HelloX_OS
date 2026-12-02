#include "mkmedia/log.h"

#include <cstdarg>
#include <cstdio>
#include <string>

namespace mkmedia {

static FILE* g_log = nullptr;

void log_set_file(const std::string& path) {
  if (g_log) { fclose(g_log); g_log = nullptr; }
  if (!path.empty()) g_log = fopen(path.c_str(), "ab");
}

static void vlog(const char* level, const char* fmt, va_list ap) {
  char buf[4096];
  vsnprintf(buf, sizeof(buf), fmt, ap);
  fprintf(stderr, "[%s] %s\n", level, buf);
  if (g_log) {
    fprintf(g_log, "[%s] %s\n", level, buf);
    fflush(g_log);
  }
}

void log_info(const char* fmt, ...) {
  va_list ap; va_start(ap, fmt); vlog("info", fmt, ap); va_end(ap);
}
void log_warn(const char* fmt, ...) {
  va_list ap; va_start(ap, fmt); vlog("warn", fmt, ap); va_end(ap);
}
void log_error(const char* fmt, ...) {
  va_list ap; va_start(ap, fmt); vlog("error", fmt, ap); va_end(ap);
}

}  // namespace mkmedia
