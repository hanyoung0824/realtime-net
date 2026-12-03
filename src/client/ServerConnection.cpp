#include "ServerConnection.hpp"

#include "ConnectionEvents.hpp"
#include "ControlPackets.hpp"
#include "EngineLog.hpp"
#include "NetworkStats.hpp"
#include "PacketRouter.hpp"

#include <cstdint>
#include <span>
#include <utility>

namespace realtimenet
{
    // 클라이언트는 통계를 보고하지 않으므로 하트비트 통계는 쌓기만 함
    ServerConnection::ServerConnection(const boost::asio::any_io_executor &executor,
                                       std::unique_ptr<ClientTransport> transport, const ClientSettings &settings,
                                       PacketRouter &router, ConnectedHandler onConnected,
                                       DisconnectedHandler onDisconnected)
        : m_settings(settings), m_transport(std::move(transport)), m_onDisconnected(std::move(onDisconnected)),
          m_heartbeatChecker(executor, std::make_shared<NetworkStats>())
    {
        router.setControlHandler(ControlType::ServerHello,
                                 [this](const std::shared_ptr<Connection> &connection, PacketReader &body) {
                                     return handleServerHello(connection, body);
                                 });
        router.setControlHandler(
            ControlType::Disconnect,
            [this](const std::shared_ptr<Connection> &, PacketReader &body) { return handleDisconnectNotice(body); });

        m_events = std::make_shared<const ConnectionEvents>(
            [onConnected = std::move(onConnected)](const std::shared_ptr<Connection> &) { onConnected(); },
            [this, &router](const std::shared_ptr<Connection> &connection, std::span<const std::uint8_t> data) {
                m_heartbeatChecker.onReceived(*connection);
                return router.processReceived(connection, data);
            },
            [this](const std::shared_ptr<Connection> &connection) { handleDisconnected(*connection); });
    }

    void ServerConnection::connect(ClientTransport::ConnectResult onResult)
    {
        m_transport->connect(m_settings.host, m_settings.port, m_settings.connectTimeout, m_events,
                             std::move(onResult));
    }

    void ServerConnection::send(std::shared_ptr<const Connection::Buffer> data)
    {
        m_transport->send(std::move(data));
    }

    void ServerConnection::close()
    {
        m_transport->close();
    }

    void ServerConnection::handleDisconnected(const Connection &connection)
    {
        m_heartbeatChecker.stop(connection);
        m_onDisconnected(std::exchange(m_disconnectReason, std::nullopt));
    }

    bool ServerConnection::handleServerHello(const std::shared_ptr<Connection> &connection, PacketReader &body)
    {
        const std::optional<control::ServerHello> hello = control::readServerHello(body);

        if (!hello)
        {
            return false;
        }

        m_heartbeatChecker.start(connection, hello->heartbeat, control::ping());
        return true;
    }

    bool ServerConnection::handleDisconnectNotice(PacketReader &body)
    {
        const std::optional<DisconnectReason> reason = control::readDisconnect(body);

        if (!reason)
        {
            return false;
        }

        engineLogInfo("Server is closing the connection: ", toString(*reason));
        m_disconnectReason = reason;
        return true;
    }
} // namespace realtimenet
