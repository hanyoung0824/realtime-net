#pragma once

#include <chrono>

namespace realtimenet
{
    // 다음 재접속 시각을 계산함. startNext()를 부를 때마다 간격이 1, 2, 4초…로 maxDelay까지 늘어남
    class ReconnectTimer
    {
    public:
        explicit ReconnectTimer(std::chrono::seconds maxDelay);

        void startNext(std::chrono::steady_clock::time_point now);

        // startNext()를 부른 뒤에만 의미가 있음
        bool isDue(std::chrono::steady_clock::time_point now) const;

        // 접속에 성공했을 때 호출. 다음 간격은 다시 1초부터 시작
        void reset();

    private:
        std::chrono::seconds getDelay() const;

    private:
        const std::chrono::seconds m_maxDelay;
        int m_attempt = 0;
        std::chrono::steady_clock::time_point m_dueTime;
    };
} // namespace realtimenet
