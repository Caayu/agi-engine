#pragma once

#include <format>
#include <string_view>
#include <utility>

namespace agi::log {

enum class Level {
    Info,
    Warn,
    Error
};

void writeMessage(Level level, std::string_view message);

template <typename... Args>
void info(std::format_string<Args...> fmt, Args&&... args) {
    writeMessage(Level::Info, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void warn(std::format_string<Args...> fmt, Args&&... args) {
    writeMessage(Level::Warn, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void error(std::format_string<Args...> fmt, Args&&... args) {
    writeMessage(Level::Error, std::format(fmt, std::forward<Args>(args)...));
}

} // namespace agi::log

#define AGI_LOG_INFO(...)  ::agi::log::info(__VA_ARGS__)
#define AGI_LOG_WARN(...)  ::agi::log::warn(__VA_ARGS__)
#define AGI_LOG_ERROR(...) ::agi::log::error(__VA_ARGS__)
