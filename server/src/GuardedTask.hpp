#pragma once

#include "realtimenet/utility/EngineLog.hpp"

#include <exception>

namespace realtimenet
{
    // 응용 코드가 들어오는 입구(타이머, post())에서 task를 부름. 던진 예외는 잡아 로그를 남기고 서버는 계속 돎
    // 패킷 핸들러의 예외를 그 연결만 끊고 넘기는 것과 같은 기준. 이 밖에서 잡히지 않은 예외는 지금처럼 abort()로 이어짐
    // 매 주기 던지는 타이머가 로그를 채우지 않게 throttle로 묶음
    template <typename Task> void runGuarded(const char *what, LogThrottle &throttle, Task &task) noexcept
    {
        try
        {
            task();
        }
        catch (const std::exception &e)
        {
            engineLogThrottled(throttle, LogLevel::Error, "Exception in ", what, ": ", e.what());
        }
        catch (...)
        {
            engineLogThrottled(throttle, LogLevel::Error, "Unknown exception in ", what);
        }
    }
} // namespace realtimenet
