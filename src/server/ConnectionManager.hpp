#pragma once

#include "ConnectionEvents.hpp"
#include "NetworkStats.hpp"
#include "ServerTransport.hpp"
#include "realtimenet/network/DisconnectReason.hpp"
#include "realtimenet/network/packet/PacketReader.hpp"
#include "realtimenet/server/ServerSettings.hpp"

#include <boost/asio/any_io_executor.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>

namespace realtimenet
{
    // 연결 하나가 접속 → ClientHello로 버전 확인 → 로그인까지 가는 동안과 그 뒤 살아 있는 동안을 맡음
    // 연결마다 단계, 로그인 시간 제한, 수신 제한, 하트비트를 한 Entry에 두고 연결이 닫히면 한 번에 지움
    // 세션은 모르고 로그인했다는 신호만 받음. 네트워크 스레드에서만 사용
    class ConnectionManager
    {
    public:
        ConnectionManager(boost::asio::any_io_executor executor, const ServerSettings &settings,
                          std::uint16_t appProtocolVersion, std::shared_ptr<NetworkStats> stats,
                          std::shared_ptr<const Connection::Buffer> serverHello,
                          std::shared_ptr<const ConnectionEvents> events);
        ~ConnectionManager();

        ConnectionManager(const ConnectionManager &) = delete;
        ConnectionManager &operator=(const ConnectionManager &) = delete;

        bool start();

        void stopAccepting();

        // 연결이 모두 닫히면 onAllClosed를 한 번 부름
        void closeAll(std::shared_ptr<const Connection::Buffer> farewell, std::function<void()> onAllClosed);

        // 패킷 하나를 받아도 되는지. 수신 제한을 넘거나 ClientHello 전에 응용 패킷이 오면 RST로 끊고 false
        bool allowPacket(const std::shared_ptr<Connection> &connection, std::uint16_t packetId);

        // ClientHello 본문을 처리. 버전이 다르면 VersionMismatch로 끊음. 형식이 틀리면 false
        bool handleClientHello(const std::shared_ptr<Connection> &connection, PacketReader &body);

        bool isHandshakeDone(const Connection &connection) const;

        // 세션을 시작했거나 이어 감. 로그인 시간 제한을 풂
        void onLoggedIn(const Connection &connection);

    private:
        // 로그인 시간 제한은 Accepted와 Handshaken 동안 돌아감
        enum class Stage
        {
            Accepted,   // 접속함. ClientHello 전이라 제어 패킷만 받음
            Handshaken, // 버전 확인을 마침. 로그인 요청을 받음
            LoggedIn,   // 세션이 붙음
        };

        struct Entry;

        static const char *toString(Stage stage);

        Entry *find(const Connection &connection) const;

        // 허용하지 않는 전환이면 로그를 남기고 false
        bool changeStage(const Connection &connection, Stage expected, Stage next);

        void handleConnected(const std::shared_ptr<Connection> &connection);

        void handleDisconnected(const Connection &connection);

        void startLoginTimer(const std::shared_ptr<Entry> &entry);

        // 이유를 알리고 정상 종료함
        void disconnect(const std::shared_ptr<Connection> &connection, DisconnectReason reason);

        std::shared_ptr<const ConnectionEvents> wrapEvents(std::shared_ptr<const Connection::Buffer> serverHello,
                                                           std::shared_ptr<const ConnectionEvents> events);

    private:
        const boost::asio::any_io_executor m_executor;
        const std::shared_ptr<NetworkStats> m_stats;
        const std::uint16_t m_appProtocolVersion;
        const double m_receivePacketsPerSecond;
        const std::chrono::seconds m_loginTimeout;
        const std::size_t m_maxConnections;
        const HeartbeatSettings m_heartbeatSettings;
        // 연결이 닫힐 때 지우므로 transport보다 나중에 소멸
        std::unordered_map<Connection::ConnectionId, std::shared_ptr<Entry>> m_entries;
        std::unique_ptr<ServerTransport> m_transport;
    };
} // namespace realtimenet
