#pragma once

#include "ClientTransport.hpp"
#include "HeartbeatChecker.hpp"
#include "realtimenet/client/ClientSettings.hpp"
#include "realtimenet/network/Connection.hpp"
#include "realtimenet/network/DisconnectReason.hpp"
#include "realtimenet/network/packet/PacketReader.hpp"

#include <boost/asio/any_io_executor.hpp>

#include <functional>
#include <memory>
#include <optional>

namespace realtimenet
{
    class PacketRouter;
    struct ConnectionEvents;

    // 서버와의 연결. 하트비트와 ServerHello, Disconnect를 처리하고 나머지 패킷은 router로 보냄
    // 다시 접속해도 같은 객체를 씀. settings와 router는 이 객체보다 오래 살아야 함
    class ServerConnection
    {
    public:
        using ConnectedHandler = std::function<void()>;

        // reason은 서버가 Disconnect로 알려 준 이유. 알리지 않고 끊었으면 없음
        using DisconnectedHandler = std::function<void(std::optional<DisconnectReason> reason)>;

        // 두 핸들러는 네트워크 스레드에서 불림
        ServerConnection(const boost::asio::any_io_executor &executor, std::unique_ptr<ClientTransport> transport,
                         const ClientSettings &settings, PacketRouter &router, ConnectedHandler onConnected,
                         DisconnectedHandler onDisconnected);

        ServerConnection(const ServerConnection &) = delete;
        ServerConnection &operator=(const ServerConnection &) = delete;

        // 아래 셋은 어느 스레드에서든 호출 가능. 자세한 동작은 ClientTransport와 같음
        void connect(ClientTransport::ConnectResult onResult);

        void send(std::shared_ptr<const Connection::Buffer> data);

        void close();

    private:
        // 아래는 네트워크 스레드에서 호출
        void handleDisconnected(const Connection &connection);

        bool handleServerHello(const std::shared_ptr<Connection> &connection, PacketReader &body);

        bool handleDisconnectNotice(PacketReader &body);

    private:
        const ClientSettings &m_settings;
        const std::unique_ptr<ClientTransport> m_transport;
        const DisconnectedHandler m_onDisconnected;
        std::shared_ptr<const ConnectionEvents> m_events;

        // 아래는 네트워크 스레드에서만 사용
        HeartbeatChecker m_heartbeatChecker;
        // 연결이 끊길 때 m_onDisconnected에 넘기고 지움
        std::optional<DisconnectReason> m_disconnectReason;
    };
} // namespace realtimenet
