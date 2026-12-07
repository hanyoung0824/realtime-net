#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>

namespace realtimenet
{
    // 다른 스레드가 넘긴 일을 모아 두었다가 메인 스레드에서 순서대로 실행함
    class MainEventQueue
    {
    public:
        // 어느 스레드에서든 호출 가능
        void post(std::function<void()> event);

        // 넘어온 일이 없어도 waitUntil()을 끝냄. 기다리기 전에 불렀으면 다음 waitUntil()이 바로 끝남
        // 어느 스레드에서든 호출 가능
        void wake();

        // 지금까지 넘어온 일을 모두 실행. 메인 스레드에서 호출
        void processAll();

        // 일이 넘어오거나 wake()가 불리거나 time이 될 때까지 기다림. 메인 스레드에서 호출
        void waitUntil(std::chrono::steady_clock::time_point time);

    private:
        std::mutex m_mutex;
        std::condition_variable m_ready;
        std::deque<std::function<void()>> m_events;
        bool m_wakeRequested = false;
    };
} // namespace realtimenet
