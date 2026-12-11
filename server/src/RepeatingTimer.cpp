#include "RepeatingTimer.hpp"

#include "GuardedTask.hpp"

#include <utility>

namespace realtimenet
{
    RepeatingTimer::RepeatingTimer(boost::asio::any_io_executor executor, std::chrono::milliseconds interval,
                                   std::function<void()> task)
        : m_timer(std::move(executor)), m_interval(interval), m_task(std::move(task))
    {
    }

    void RepeatingTimer::start()
    {
        m_next = std::chrono::steady_clock::now() + m_interval;
        schedule();
    }

    void RepeatingTimer::stop()
    {
        m_timer.cancel();
    }

    void RepeatingTimer::schedule()
    {
        m_timer.expires_at(m_next);
        m_timer.async_wait([this](const boost::system::error_code &ec) {
            if (ec)
            {
                return;
            }

            runGuarded("timer task", m_exceptionLog, m_task);

            const auto now = std::chrono::steady_clock::now();
            m_next += m_interval;

            if (m_next <= now)
            {
                m_next = now + m_interval;
            }

            schedule();
        });
    }
} // namespace realtimenet
