#pragma once

#include "realtimenet/network/Connection.hpp"
#include "realtimenet/network/HeartbeatSettings.hpp"
#include "realtimenet/network/internal/NetworkStats.hpp"

#include <boost/asio.hpp>

#include <memory>

namespace realtimenet
{
    // 연결 하나의 하트비트. Connection 인터페이스만 쓰므로 프로토콜과 무관함. 네트워크 스레드에서만 사용
    class Heartbeat
    {
    public:
        // stats에는 하트비트로 끊은 횟수를 쌓음. null이면 쌓지 않음
        Heartbeat(boost::asio::any_io_executor executor, std::shared_ptr<NetworkStats> stats);
        ~Heartbeat();

        Heartbeat(const Heartbeat &) = delete;
        Heartbeat &operator=(const Heartbeat &) = delete;

        // interval마다 pingData를 보내고(null이면 안 보냄) timeout 동안 받은 게 없으면 연결을 RST로 끊음
        // interval이 0이면 아무것도 하지 않음. 이미 돌고 있으면 새 값으로 다시 시작
        void start(const std::shared_ptr<Connection> &connection, const HeartbeatSettings &settings,
                   std::shared_ptr<const Connection::Buffer> pingData);

        // 연결에서 무엇이든 받았을 때 호출
        void onReceived();

        void stop();

    private:
        struct Timer;

        boost::asio::any_io_executor m_executor;
        const std::shared_ptr<NetworkStats> m_stats;
        // 대기 중인 콜백은 weak_ptr로 잡아 이 객체가 먼저 사라져도 안전함
        std::shared_ptr<Timer> m_timer;
    };
} // namespace realtimenet
