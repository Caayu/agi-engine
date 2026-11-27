#include "agi/core/Log.hpp"
#include <chrono>
#include <cstdio>
#include <ctime>
#include <iostream>
#include <mutex>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace agi::log {

namespace {
std::mutex g_logMutex;
} // namespace

void writeMessage(Level level, std::string_view message) {
    std::scoped_lock lock(g_logMutex);

    const auto now = std::chrono::system_clock::now();
    const std::time_t nowTime = std::chrono::system_clock::to_time_t(now);
    std::tm localTm{};
#ifdef _WIN32
    localtime_s(&localTm, &nowTime);
#else
    localtime_r(&nowTime, &localTm);
#endif

    const char* levelTag = "INFO";
    switch (level) {
        case Level::Info:  levelTag = "INFO "; break;
        case Level::Warn:  levelTag = "WARN "; break;
        case Level::Error: levelTag = "ERROR"; break;
    }

    char timeBuf[16]{};
    std::snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d:%02d",
                  localTm.tm_hour, localTm.tm_min, localTm.tm_sec);

    const std::string formatted = std::format("[{}] [{}] {}\n", timeBuf, levelTag, message);

    std::ostream& stream = (level == Level::Error) ? std::cerr : std::cout;
    stream << formatted;
    stream.flush();

#ifdef _WIN32
    OutputDebugStringA(formatted.c_str());
#endif
}

} // namespace agi::log
