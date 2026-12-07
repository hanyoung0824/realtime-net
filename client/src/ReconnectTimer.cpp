#include "ReconnectTimer.hpp"

#include "realtimenet/utility/internal/EngineLog.hpp"

#include <algorithm>

namespace realtimenet
{
    ReconnectTimer::ReconnectTimer(std::chrono::seconds maxDelay) : m_maxDelay(maxDelay) {}

    void ReconnectTimer::startNext(std::chrono::steady_clock::time_point now)
    {
        ++m_attempt;
        const std::chrono::seconds delay = getDelay();
        m_dueTime = now + delay;
        engineLogInfo("Reconnecting in ", delay.count(), "s (attempt ", m_attempt, ")");
    }

    bool ReconnectTimer::isDue(std::chrono::steady_clock::time_point now) const
    {
        return now >= m_dueTime;
    }

    void ReconnectTimer::reset()
    {
        m_attempt = 0;
    }

    std::chrono::seconds ReconnectTimer::getDelay() const
    {
        std::chrono::seconds delay(1);

        for (int i = 1; i < m_attempt && delay < m_maxDelay; ++i)
        {
            delay *= 2;
        }

        return std::min(delay, m_maxDelay);
    }
} // namespace realtimenet
