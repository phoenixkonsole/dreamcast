// Stand-in for plog: levels, operator<< and .printf(), written to stderr
// (dbgio on the Dreamcast). Levels above D3_LOG_MAX vanish at compile time.
#pragma once
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#ifndef D3_LOG_MAX
#define D3_LOG_MAX 6
#endif

namespace plog {
class IAppender;
enum Severity { none, fatal, error, warning, info, debug, verbose };
static inline void init(Severity, IAppender *) {} // modules share the log of the program
extern Severity maxSeverity;

class Record {
  Severity sev;
  std::string text;
public:
  explicit Record(Severity s) : sev(s) {}
  ~Record();
  Record &ref() { return *this; }
  Record &operator<<(const char *s) { text += s ? s : "(null)"; return *this; }
  Record &operator<<(char *s) { return *this << (const char *)s; }
  Record &operator<<(const std::string &s) { text += s; return *this; }
  Record &operator<<(std::string_view s) { text += s; return *this; }
  Record &operator<<(const std::filesystem::path &p) { text += p.string(); return *this; }
  Record &operator<<(char c) { text += c; return *this; }
  template <class T> Record &operator<<(const std::vector<T> &v) {
    for (const auto &e : v) *this << e << ' ';
    return *this;
  }
  template <class T, std::enable_if_t<std::is_arithmetic_v<T> || std::is_enum_v<T>, int> = 0>
  Record &operator<<(T v) {
    char b[32];
    if constexpr (std::is_floating_point_v<T>) snprintf(b, sizeof b, "%g", (double)v);
    else snprintf(b, sizeof b, "%lld", (long long)v);
    text += b;
    return *this;
  }
  template <class T> Record &operator<<(T *p) {
    char b[32];
    snprintf(b, sizeof b, "%p", (const void *)p);
    text += b;
    return *this;
  }
  Record &printf(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
};
} // namespace plog

#define PLOG_ON(s) ((int)(s) <= D3_LOG_MAX && (s) <= plog::maxSeverity)
#define PLOG(s) if (!PLOG_ON(s)) {;} else plog::Record(s).ref()
#define PLOG_IF(s, c) if (!PLOG_ON(s) || !(c)) {;} else plog::Record(s).ref()
#define LOG_VERBOSE PLOG(plog::verbose)
#define LOG_DEBUG PLOG(plog::debug)
#define LOG_INFO PLOG(plog::info)
#define LOG_WARNING PLOG(plog::warning)
#define LOG_ERROR PLOG(plog::error)
#define LOG_FATAL PLOG(plog::fatal)
#define LOG_DEBUG_IF(c) PLOG_IF(plog::debug, c)
#define LOG_WARNING_IF(c) PLOG_IF(plog::warning, c)
