#include "log.h"

namespace plog {
Severity maxSeverity = info;

Record::~Record() {
  static const char *const names[] = {"", "FATAL", "ERROR", "WARN", "INFO", "DEBUG", "VERB"};
  if (!text.empty() && text.back() == '\n') text.pop_back();
  fprintf(stderr, "[%s] %s\n", names[sev], text.c_str());
}

Record &Record::printf(const char *fmt, ...) {
  char b[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  text += b;
  return *this;
}
} // namespace plog

void InitLog(plog::Severity level, bool, bool) { plog::maxSeverity = level; }
