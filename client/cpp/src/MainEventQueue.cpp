#include "MainEventQueue.hpp"

#include <utility>

namespace realtimenet
{
    void MainEventQueue::post(std::function<void()> event)
    {
        {
            const std::lock_guard lock(m_mutex);
            m_events.push_back(std::move(event));
        }
        m_ready.notify_one();
    }

    void MainEventQueue::wake()
    {
        {
            const std::lock_guard lock(m_mutex);
            m_wakeRequested = true;
        }
        m_ready.notify_one();
    }

    void MainEventQueue::processAll()
    {
        std::deque<std::function<void()>> events;
        {
            const std::lock_guard lock(m_mutex);
            events.swap(m_events);
        }

        for (const std::function<void()> &event : events)
        {
            event();
        }
    }

    void MainEventQueue::waitUntil(std::chrono::steady_clock::time_point time)
    {
        std::unique_lock lock(m_mutex);
        m_ready.wait_until(lock, time, [this] { return !m_events.empty() || m_wakeRequested; });
        m_wakeRequested = false;
    }
} // namespace realtimenet
