#include "ConnectionRegistry.hpp"

#include "realtimenet/network/internal/ControlPackets.hpp"
#include "realtimenet/network/internal/TcpStream.hpp"
#include "realtimenet/network/internal/WebSocketStream.hpp"
#include "realtimenet/utility/internal/EngineLog.hpp"

#include <boost/asio.hpp>

#include <array>
#include <vector>

namespace realtimenet
{
    namespace
    {
        // 받지 않을 소켓에 이유를 알리고 닫음. 클라이언트가 보낸 것을 읽지 않은 채 닫으면 RST가 나가
        // 이유까지 버려지므로, 이유를 보내고 보낼 것이 끝났음을 알린 뒤 상대가 닫을 때까지 받은 것을 버림
        // closeTimeout이 지나면 그냥 닫음
        template <typename Stream> class RefusedSocket : public std::enable_shared_from_this<RefusedSocket<Stream>>
        {
        public:
            RefusedSocket(typename Stream::Socket socket, std::chrono::seconds closeTimeout)
                : m_socket(std::move(socket)), m_timer(m_socket.get_executor()), m_closeTimeout(closeTimeout)
            {
                Stream::configure(m_socket);
            }

            void start(std::shared_ptr<const Connection::Buffer> notice)
            {
                m_timer.expires_after(m_closeTimeout);
                m_timer.async_wait([self = this->shared_from_this()](const boost::system::error_code &ec) {
                    if (!ec)
                    {
                        self->close();
                    }
                });

                Stream::asyncWrite(
                    m_socket, boost::asio::buffer(*notice),
                    [self = this->shared_from_this(), notice](const boost::system::error_code &ec, std::size_t) {
                        if (ec)
                        {
                            self->close();
                            return;
                        }

                        // WebSocket은 닫기가 상대의 Close 프레임을 받을 때까지 기다리며 버려 줌. 닫기
                        // 중에 읽기를 새로 걸 수 없으므로 닫기가 끝난 뒤 남은 것을 버림
                        Stream::asyncCloseSend(self->m_socket, [self](const boost::system::error_code &closeError) {
                            if (closeError)
                            {
                                self->close();
                                return;
                            }

                            self->drain();
                        });
                    });
            }

        private:
            void drain()
            {
                Stream::asyncReadSome(
                    m_socket, boost::asio::buffer(m_discard),
                    [self = this->shared_from_this()](const boost::system::error_code &ec, std::size_t) {
                        if (ec)
                        {
                            self->close();
                            return;
                        }

                        self->drain();
                    });
            }

            void close()
            {
                m_timer.cancel();
                boost::system::error_code ignored;
                Stream::lowestLayer(m_socket).close(ignored);
            }

        private:
            typename Stream::Socket m_socket;
            boost::asio::steady_timer m_timer;
            const std::chrono::seconds m_closeTimeout;
            std::array<std::uint8_t, 256> m_discard{};
        };
    } // namespace

    template <typename Stream>
    ConnectionRegistry<Stream>::ConnectionRegistry(std::shared_ptr<const ConnectionEvents> events,
                                                   ConnectionOptions options, ServerTransport::CanAccept canAccept)
        : m_events(std::move(events)), m_options(options), m_canAccept(std::move(canAccept))
    {
    }

    template <typename Stream> void ConnectionRegistry<Stream>::addConnection(Socket socket)
    {
        // 종료 직전에 수락된 소켓. 소멸하면서 닫힘
        if (m_state != State::Open)
        {
            engineLogDebug("Connection refused while shutting down");
            return;
        }

        if (!m_canAccept(m_connections.size()))
        {
            refuse(std::move(socket));
            return;
        }

        const Connection::ConnectionId id = m_nextId++;
        auto connection = std::make_shared<StreamConnection<Stream>>(
            std::move(socket), m_events, id, m_options,
            [this](Connection::ConnectionId closedId) { removeConnection(closedId); });

        m_connections.emplace(id, connection);
        engineLogDebug("Connection ", id, " added (", m_connections.size(), " connected)");

        connection->start();
    }

    template <typename Stream> void ConnectionRegistry<Stream>::refuse(Socket socket)
    {
        ++m_options.stats->refusedConnections;
        ++m_refusedSinceLog;
        const auto now = std::chrono::steady_clock::now();

        if (now - m_lastRefusalLog >= std::chrono::seconds(1))
        {
            engineLogWarning("Server full (", m_connections.size(), " connections), refused ", m_refusedSinceLog,
                             " connection(s)");
            m_refusedSinceLog = 0;
            m_lastRefusalLog = now;
        }

        std::make_shared<RefusedSocket<Stream>>(std::move(socket), m_options.closeTimeout)
            ->start(control::disconnect(DisconnectReason::ServerFull));
    }

    template <typename Stream> void ConnectionRegistry<Stream>::removeConnection(Connection::ConnectionId id)
    {
        if (m_connections.erase(id) > 0)
        {
            engineLogDebug("Connection ", id, " removed (", m_connections.size(), " connected)");
        }

        notifyIfAllClosed();
    }

    template <typename Stream>
    void ConnectionRegistry<Stream>::closeAll(std::shared_ptr<const Connection::Buffer> farewell,
                                              std::function<void()> onAllClosed)
    {
        if (m_state != State::Open)
        {
            return;
        }

        m_state = State::Closing;
        m_onAllClosed = std::move(onAllClosed);

        // 연결이 닫히면 removeConnection()이 목록을 바꾸므로 복사해 두고 닫음. 연결은 닫힐 때까지 목록에 남음
        std::vector<std::shared_ptr<StreamConnection<Stream>>> connections;
        connections.reserve(m_connections.size());

        for (const auto &[id, connection] : m_connections)
        {
            connections.push_back(connection);
        }

        engineLogInfo("Closing ", connections.size(), " connections");

        for (const std::shared_ptr<StreamConnection<Stream>> &connection : connections)
        {
            connection->send(farewell);
            connection->close();
        }

        notifyIfAllClosed();
    }

    template <typename Stream> void ConnectionRegistry<Stream>::notifyIfAllClosed()
    {
        if (m_state != State::Closing || !m_connections.empty())
        {
            return;
        }

        engineLogInfo("All connections closed");
        m_state = State::Closed;
        const std::function<void()> onAllClosed = std::move(m_onAllClosed);

        if (onAllClosed)
        {
            onAllClosed();
        }
    }

    template class ConnectionRegistry<TcpStream>;
    template class ConnectionRegistry<WebSocketStream>;
} // namespace realtimenet
