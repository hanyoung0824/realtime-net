#include "ConnectionManager.hpp"

#include "ControlPackets.hpp"
#include "EngineLog.hpp"
#include "Heartbeat.hpp"
#include "ServerTransportFactory.hpp"
#include "realtimenet/utility/TokenBucket.hpp"

#include <boost/asio/steady_timer.hpp>

#include <optional>
#include <span>
#include <utility>

namespace realtimenet
{
    // 연결 하나의 상태
    struct ConnectionManager::Entry
    {
        Entry(const boost::asio::any_io_executor &executor, const std::shared_ptr<Connection> &connection,
              double receivePacketsPerSecond, std::shared_ptr<NetworkStats> stats)
            : connection(connection), receiveBucket(receivePacketsPerSecond, receivePacketsPerSecond),
              loginTimer(executor), heartbeat(executor, std::move(stats))
        {
        }

        std::weak_ptr<Connection> connection;
        Stage stage = Stage::Accepted;
        // 1초 분량까지는 몰아서 받아도 됨. 비정상적인 양만 막으므로 넉넉하게 정함
        TokenBucket receiveBucket;
        // 로그인하지 않은 연결이 하트비트만 보내며 자리를 차지하지 못하게 함
        boost::asio::steady_timer loginTimer;
        // 서버는 Ping을 보내지 않고 timeout만 검사함. 간격은 ServerHello로 알려 클라이언트가 Ping을 보냄
        Heartbeat heartbeat;
    };

    ConnectionManager::ConnectionManager(boost::asio::any_io_executor executor, const ServerSettings &settings,
                                         std::uint16_t appProtocolVersion, std::shared_ptr<NetworkStats> stats,
                                         std::shared_ptr<const Connection::Buffer> serverHello,
                                         std::shared_ptr<const ConnectionEvents> events)
        : m_executor(executor), m_stats(std::move(stats)), m_appProtocolVersion(appProtocolVersion),
          m_receivePacketsPerSecond(settings.receivePacketsPerSecond), m_loginTimeout(settings.loginTimeout),
          m_maxConnections(settings.maxConnections), m_heartbeatSettings(settings.heartbeat),
          m_transport(
              makeServerTransport(executor, settings, wrapEvents(std::move(serverHello), std::move(events)), m_stats,
                                  [this](std::size_t connectionCount) { return connectionCount < m_maxConnections; }))
    {
    }

    ConnectionManager::~ConnectionManager() = default;

    bool ConnectionManager::start()
    {
        if (!m_transport)
        {
            engineLogError("Unsupported transport");
            return false;
        }

        return m_transport->start();
    }

    void ConnectionManager::stopAccepting()
    {
        m_transport->stopAccepting();
    }

    void ConnectionManager::closeAll(std::shared_ptr<const Connection::Buffer> farewell,
                                     std::function<void()> onAllClosed)
    {
        m_transport->closeAll(std::move(farewell), std::move(onAllClosed));
    }

    bool ConnectionManager::allowPacket(const std::shared_ptr<Connection> &connection, std::uint16_t packetId)
    {
        Entry *entry = find(*connection);

        // 어기면 RST로 끊음. 연결이 닫히는 중이 되므로 남은 데이터는 잘못된 데이터로 따로 처리되지 않음
        if (entry && !entry->receiveBucket.tryTake())
        {
            engineLogWarning("Receive rate over ", m_receivePacketsPerSecond, " packets/s from ",
                             connection->getAddress(), ", resetting");
            ++m_stats->receiveLimitResets;
            connection->reset();
            return false;
        }

        if (packetId != controlPacketId && !isHandshakeDone(*connection))
        {
            engineLogWarning("Packet ", packetId, " before ClientHello from ", connection->getAddress(), ", resetting");
            connection->reset();
            return false;
        }

        ++m_stats->packetsIn;
        return true;
    }

    bool ConnectionManager::handleClientHello(const std::shared_ptr<Connection> &connection, PacketReader &body)
    {
        const std::optional<control::ClientHello> hello = control::readClientHello(body);

        if (!hello)
        {
            return false;
        }

        if (hello->engineVersion != engineProtocolVersion || hello->appVersion != m_appProtocolVersion)
        {
            engineLogWarning("Version mismatch from ", connection->getAddress(), ": engine ", hello->engineVersion,
                             " (server ", engineProtocolVersion, "), app ", hello->appVersion, " (server ",
                             m_appProtocolVersion, "), closing");
            disconnect(connection, DisconnectReason::VersionMismatch);
            return true;
        }

        // 두 번째 ClientHello는 잘못된 패킷으로 보고 끊음
        return changeStage(*connection, Stage::Accepted, Stage::Handshaken);
    }

    bool ConnectionManager::isHandshakeDone(const Connection &connection) const
    {
        const Entry *entry = find(connection);
        return entry && entry->stage != Stage::Accepted;
    }

    void ConnectionManager::onLoggedIn(const Connection &connection)
    {
        if (changeStage(connection, Stage::Handshaken, Stage::LoggedIn))
        {
            find(connection)->loginTimer.cancel();
        }
    }

    const char *ConnectionManager::toString(Stage stage)
    {
        switch (stage)
        {
            case Stage::Accepted:
                return "Accepted";
            case Stage::Handshaken:
                return "Handshaken";
            case Stage::LoggedIn:
                return "LoggedIn";
        }

        return "Unknown";
    }

    ConnectionManager::Entry *ConnectionManager::find(const Connection &connection) const
    {
        const auto it = m_entries.find(connection.getId());
        return it == m_entries.end() ? nullptr : it->second.get();
    }

    bool ConnectionManager::changeStage(const Connection &connection, Stage expected, Stage next)
    {
        Entry *entry = find(connection);

        if (!entry || entry->stage != expected)
        {
            engineLogWarning("Unexpected connection state change from ", connection.getAddress(), ": ",
                             entry ? toString(entry->stage) : "none", " -> ", toString(next));
            return false;
        }

        engineLogDebug("Connection ", connection.getId(), " state: ", toString(expected), " -> ", toString(next));
        entry->stage = next;
        return true;
    }

    void ConnectionManager::handleConnected(const std::shared_ptr<Connection> &connection)
    {
        auto entry = std::make_shared<Entry>(m_executor, connection, m_receivePacketsPerSecond, m_stats);
        entry->heartbeat.start(connection, m_heartbeatSettings, nullptr);
        startLoginTimer(entry);
        m_entries.insert_or_assign(connection->getId(), std::move(entry));
        ++m_stats->connectionsOpened;
    }

    void ConnectionManager::handleDisconnected(const Connection &connection)
    {
        // 타이머가 함께 소멸하면서 대기 중인 콜백은 취소됨
        m_entries.erase(connection.getId());
        ++m_stats->connectionsClosed;
    }

    void ConnectionManager::startLoginTimer(const std::shared_ptr<Entry> &entry)
    {
        // 0이면 제한 없음
        if (m_loginTimeout.count() == 0)
        {
            return;
        }

        entry->loginTimer.expires_after(m_loginTimeout);
        entry->loginTimer.async_wait([this, weak = std::weak_ptr<Entry>(entry)](const boost::system::error_code &ec) {
            const std::shared_ptr<Entry> entry = weak.lock();

            if (ec || !entry)
            {
                return;
            }

            const std::shared_ptr<Connection> connection = entry->connection.lock();

            if (connection && !connection->isClosed())
            {
                engineLogWarning("Login timeout from ", connection->getAddress(), ", closing");
                ++m_stats->loginTimeouts;
                disconnect(connection, DisconnectReason::LoginTimeout);
            }
        });
    }

    void ConnectionManager::disconnect(const std::shared_ptr<Connection> &connection, DisconnectReason reason)
    {
        connection->send(control::disconnect(reason));
        connection->close();
    }

    std::shared_ptr<const ConnectionEvents> ConnectionManager::wrapEvents(
        std::shared_ptr<const Connection::Buffer> serverHello, std::shared_ptr<const ConnectionEvents> events)
    {
        return std::make_shared<const ConnectionEvents>(
            [this, serverHello = std::move(serverHello), events](const std::shared_ptr<Connection> &connection) {
                connection->send(serverHello);
                handleConnected(connection);
                events->onConnected(connection);
            },
            [this, events](const std::shared_ptr<Connection> &connection, std::span<const std::uint8_t> data) {
                if (Entry *entry = find(*connection))
                {
                    entry->heartbeat.onReceived();
                }

                return events->onReceive(connection, data);
            },
            [this, events](const std::shared_ptr<Connection> &connection) {
                handleDisconnected(*connection);
                events->onDisconnected(connection);
            });
    }
} // namespace realtimenet
