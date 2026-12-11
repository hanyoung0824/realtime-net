#include "realtimenet/network/Heartbeat.hpp"

#include "realtimenet/utility/EngineLog.hpp"

#include <chrono>
#include <utility>

namespace realtimenet
{
    struct Heartbeat::Timer
    {
        Timer(boost::asio::any_io_executor executor, const std::shared_ptr<Connection> &connection,
              const HeartbeatSettings &settings, std::shared_ptr<const Connection::Buffer> pingData,
              std::shared_ptr<NetworkStats> stats)
            : connection(connection), settings(settings), pingData(std::move(pingData)), stats(std::move(stats)),
              timer(std::move(executor)), lastReceiveTime(std::chrono::steady_clock::now())
        {
        }

        static void schedule(const std::shared_ptr<Timer> &self)
        {
            self->timer.expires_after(self->settings.interval);
            self->timer.async_wait([weak = std::weak_ptr<Timer>(self)](const boost::system::error_code &ec) {
                const std::shared_ptr<Timer> self = weak.lock();

                if (!ec && self)
                {
                    onTimer(self);
                }
            });
        }

        static void onTimer(const std::shared_ptr<Timer> &self)
        {
            const std::shared_ptr<Connection> connection = self->connection.lock();

            if (!connection || connection->isClosed())
            {
                return;
            }

            const auto idleTime = std::chrono::steady_clock::now() - self->lastReceiveTime;

            if (self->settings.timeout.count() > 0 && idleTime >= self->settings.timeout)
            {
                static thread_local LogThrottle throttle;
                engineLogThrottled(throttle, LogLevel::Warning, "Heartbeat timeout from ", connection->getAddress(),
                                   ", resetting");

                if (self->stats)
                {
                    ++self->stats->heartbeatResets;
                }

                // 응답 없는 상대라 정상 종료를 기다려도 소용없음
                connection->reset();
                return;
            }

            if (self->pingData)
            {
                connection->send(self->pingData);
            }

            schedule(self);
        }

        std::weak_ptr<Connection> connection;
        const HeartbeatSettings settings;
        const std::shared_ptr<const Connection::Buffer> pingData;
        const std::shared_ptr<NetworkStats> stats;
        boost::asio::steady_timer timer;
        std::chrono::steady_clock::time_point lastReceiveTime;
    };

    Heartbeat::Heartbeat(boost::asio::any_io_executor executor, std::shared_ptr<NetworkStats> stats)
        : m_executor(std::move(executor)), m_stats(std::move(stats))
    {
    }

    Heartbeat::~Heartbeat() = default;

    void Heartbeat::start(const std::shared_ptr<Connection> &connection, const HeartbeatSettings &settings,
                          std::shared_ptr<const Connection::Buffer> pingData)
    {
        stop();

        if (connection->isClosed() || settings.interval.count() == 0)
        {
            return;
        }

        m_timer = std::make_shared<Timer>(m_executor, connection, settings, std::move(pingData), m_stats);
        Timer::schedule(m_timer);
    }

    void Heartbeat::onReceived()
    {
        if (m_timer)
        {
            m_timer->lastReceiveTime = std::chrono::steady_clock::now();
        }
    }

    void Heartbeat::stop()
    {
        // 타이머가 함께 소멸하면서 대기 중인 콜백은 취소됨
        m_timer.reset();
    }
} // namespace realtimenet
