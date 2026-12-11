#pragma once

#include "realtimenet/utility/Log.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>

// 엔진 코드가 로그를 남길 때 씀. 응용의 Log.hpp와 같은 모양이며 engine 로거로 감
// 로그 시스템을 시작하거나 flush하는 것은 Logger.hpp
namespace realtimenet
{
    bool isEngineLogEnabled(LogLevel level);

    void writeEngineLog(LogLevel level, std::string message);

    // 걸러질 로그는 문자열을 만들기 전에 버림
    template <typename... Args> void engineLog(LogLevel level, const Args &...args)
    {
        if (isEngineLogEnabled(level))
        {
            writeEngineLog(level, formatLog(args...));
        }
    }

    template <typename... Args> void engineLogDebug(const Args &...args)
    {
        engineLog(LogLevel::Debug, args...);
    }

    template <typename... Args> void engineLogInfo(const Args &...args)
    {
        engineLog(LogLevel::Info, args...);
    }

    template <typename... Args> void engineLogWarning(const Args &...args)
    {
        engineLog(LogLevel::Warning, args...);
    }

    template <typename... Args> void engineLogError(const Args &...args)
    {
        engineLog(LogLevel::Error, args...);
    }

    // 같은 종류의 로그를 interval에 한 번만 남김. 그사이 버린 개수는 다음에 남기는 로그에 붙음
    // 상대가 패킷마다, 연결마다 일으킬 수 있는 경고가 쏟아져 로그 큐를 채우지 않게 함
    // 호출하는 곳마다 static thread_local로 하나씩 둠. 스레드마다 따로 세므로 잠금 없음
    class LogThrottle
    {
    public:
        explicit LogThrottle(std::chrono::steady_clock::duration interval = std::chrono::seconds(1))
            : m_interval(interval)
        {
        }

        // 지금 남겨도 되면 true를 돌려주고 그동안 버린 개수를 suppressed에 넣음
        bool allow(std::uint64_t &suppressed)
        {
            const auto now = std::chrono::steady_clock::now();

            if (m_logged && now - m_last < m_interval)
            {
                ++m_suppressed;
                return false;
            }

            m_logged = true;
            m_last = now;
            suppressed = std::exchange(m_suppressed, 0);
            return true;
        }

    private:
        const std::chrono::steady_clock::duration m_interval;
        std::chrono::steady_clock::time_point m_last;
        bool m_logged = false;
        std::uint64_t m_suppressed = 0;
    };

    template <typename... Args> void engineLogThrottled(LogThrottle &throttle, LogLevel level, const Args &...args)
    {
        if (!isEngineLogEnabled(level))
        {
            return;
        }

        std::uint64_t suppressed = 0;

        if (!throttle.allow(suppressed))
        {
            return;
        }

        if (suppressed > 0)
        {
            writeEngineLog(level, formatLog(args..., " (", suppressed, " similar suppressed)"));
        }
        else
        {
            writeEngineLog(level, formatLog(args...));
        }
    }
} // namespace realtimenet
