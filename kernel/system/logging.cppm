export module gloxor.system.logging;
import glox;
import std.compat;
import gloxor.mutex;

#include "glox/macros.hpp"

export namespace gx {
class buffer_stream
{
    int i = 0;
    char buffer[512];
    gx::irq_spin_lock lock_;

public:
    size_t write(char c)
    {
        if (i == sizeof(buffer)) {
            flush_unlocked();
            i = 0;
        }
        if (c != '\n') {
            buffer[i++] = c;
        } else {
            buffer[i++] = '\r';
            buffer[i++] = '\n';
            flush_unlocked();
        }

        return i;
    }

    void lock()
    {
        lock_.lock();
    }
    void unlock()
    {
        lock_.unlock();
    }
    size_t flush();
    size_t flush_unlocked();
};
enum class log_level
{
    FATAL,
    TRACE,
    DEBUG,
};

inline gx::buffer_stream log_stream;
inline log_level log_level_cap = log_level(LOG_LEVEL);

template <typename... Args>
void print(glox::format_string<Args...> fmt, Args&&... args)
{
    glox::unique_lock _ { log_stream };
    glox::format_to(log_stream, fmt, FORWARD(args)...);
}
template <typename... Args>
void println(glox::format_string<Args...> fmt, Args&&... args)
{
    glox::unique_lock _ { log_stream };
    glox::format_to(log_stream, fmt, FORWARD(args)...);
    log_stream.write('\r');
    log_stream.write('\n');
    log_stream.flush();
}
template <typename... Args>
void log(log_level lvl, glox::format_string<Args...> fmt, Args&&... args)
{
    glox::unique_lock _ { log_stream };
    if (lvl < log_level_cap)
        glox::format_to(log_stream, fmt, FORWARD(args)...);
}
template <typename... Args>
void logln(log_level lvl, glox::format_string<Args...> fmt, Args&&... args)
{
    glox::unique_lock _ { log_stream };
    if (lvl < log_level_cap) {
        glox::format_to(log_stream, fmt, FORWARD(args)...);
        log_stream.write('\r');
        log_stream.write('\n');
        log_stream.flush();
    }
}
template <typename... Args>
void log_fatal(glox::format_string<Args...> fmt, Args&&... args)
{
    glox::unique_lock _ { log_stream };
    if (log_level::FATAL < log_level_cap)
        glox::format_to(log_stream, fmt, FORWARD(args)...);
}
template <typename... Args>
void log_trace(glox::format_string<Args...> fmt, Args&&... args)
{
    glox::unique_lock _ { log_stream };
    if (log_level::TRACE < log_level_cap) {
        glox::format_to(log_stream, fmt, FORWARD(args)...);
    }
}
template <typename... Args>
void log_debug(glox::format_string<Args...> fmt, Args&&... args)
{
    glox::unique_lock _ { log_stream };
    if (log_level::DEBUG < log_level_cap)
        glox::format_to(log_stream, fmt, FORWARD(args)...);
}
template <typename... Args>
void logln_fatal(glox::format_string<Args...> fmt, Args&&... args)
{
    glox::unique_lock _ { log_stream };
    if (log_level::FATAL < log_level_cap) {
        glox::format_to(log_stream, fmt, FORWARD(args)...);
        log_stream.write('\r');
        log_stream.write('\n');
        log_stream.flush();
    }
}
template <typename... Args>
void logln_trace(glox::format_string<Args...> fmt, Args&&... args)
{
    glox::unique_lock _ { log_stream };
    if (log_level::TRACE < log_level_cap) {
        glox::format_to(log_stream, fmt, FORWARD(args)...);
        log_stream.write('\r');
        log_stream.write('\n');
        log_stream.flush();
    }
}
template <typename... Args>
void logln_debug(glox::format_string<Args...> fmt, Args&&... args)
{
    glox::unique_lock _ { log_stream };
    if (log_level::DEBUG < log_level_cap) {
        glox::format_to(log_stream, fmt, FORWARD(args)...);
        log_stream.write('\r');
        log_stream.write('\n');
        log_stream.flush();
    }
}
} // namespace gx

using gx::log_level;
using gx::log_stream;
