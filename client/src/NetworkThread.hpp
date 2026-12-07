#pragma once

#include <boost/asio/any_io_executor.hpp>
#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>

#include <optional>
#include <thread>

namespace realtimenet
{
    // io_context와 이를 돌리는 스레드. 시작했으면 소멸하기 전에 finish()를 불러야 함
    // 시작과 종료는 메인 스레드에서만 호출
    class NetworkThread
    {
    public:
        boost::asio::any_io_executor getExecutor();

        bool isRunning() const;

        void start();

        // 남은 작업이 끝날 때까지 기다림. 연결은 먼저 닫아 두어야 함
        void finish();

    private:
        using WorkGuard = boost::asio::executor_work_guard<boost::asio::io_context::executor_type>;

        boost::asio::io_context m_ioContext;
        // 연결이 없는 동안에도 스레드가 끝나지 않게 붙잡음. finish()에서 놓음
        std::optional<WorkGuard> m_workGuard;
        std::thread m_thread;
    };
} // namespace realtimenet
