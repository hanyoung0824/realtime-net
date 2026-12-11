#pragma once

#include "realtimenet/utility/EngineLog.hpp"

#include <boost/asio.hpp>

#include <chrono>
#include <functional>

namespace realtimenet
{
    // interval마다 task를 부름. 다음 시각은 앞 시각에 interval을 더해 정하므로 처리가 늦어도 주기가 밀리지 않음
    // 많이 밀려 한 주기 넘게 늦으면 놓친 만큼 몰아 부르지 않고 지금부터 다시 맞춤. 네트워크 스레드에서만 사용
    class RepeatingTimer
    {
    public:
        RepeatingTimer(boost::asio::any_io_executor executor, std::chrono::milliseconds interval,
                       std::function<void()> task);

        RepeatingTimer(const RepeatingTimer &) = delete;
        RepeatingTimer &operator=(const RepeatingTimer &) = delete;

        void start();

        void stop();

    private:
        void schedule();

    private:
        boost::asio::steady_timer m_timer;
        const std::chrono::milliseconds m_interval;
        const std::function<void()> m_task;
        std::chrono::steady_clock::time_point m_next;
        // task가 던진 예외 로그. 타이머마다 따로 묶음
        LogThrottle m_exceptionLog;
    };
} // namespace realtimenet
