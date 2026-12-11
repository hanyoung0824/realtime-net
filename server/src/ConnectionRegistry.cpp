#include "ConnectionRegistry.hpp"

#include "realtimenet/network/ControlPackets.hpp"
#include "realtimenet/network/PrivateAddress.hpp"
#include "realtimenet/network/TcpStream.hpp"
#include "realtimenet/network/WebSocketStream.hpp"
#include "realtimenet/utility/EngineLog.hpp"

#include <boost/asio.hpp>

#include <array>
#include <sstream>
#include <string>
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
                                                   ConnectionOptions options, std::size_t maxConnectionsPerAddress,
                                                   ServerTransport::CanAccept canAccept)
        : m_events(std::move(events)), m_options(options), m_maxConnectionsPerAddress(maxConnectionsPerAddress),
          m_canAccept(std::move(canAccept))
    {
    }

    template <typename Stream>
    void ConnectionRegistry<Stream>::addConnection(Socket socket, std::string forwardedAddress)
    {
        // 종료 직전에 수락된 소켓. 소멸하면서 닫힘
        if (m_state != State::Open)
        {
            engineLogDebug("Connection refused while shutting down");
            return;
        }

        if (!m_canAccept(m_connections.size()))
        {
            refuse(std::move(socket), "Server full (" + std::to_string(m_connections.size()) + " connections)");
            return;
        }

        boost::system::error_code ec;
        const boost::asio::ip::tcp::endpoint peer = Stream::lowestLayer(socket).remote_endpoint(ec);

        // 로그에 남길 주소. 프록시를 거쳤으면 접속자 IP와 프록시 주소를 함께 둠. 비어 있으면 연결이 소켓 주소를 씀
        std::string displayAddress;
        // 주소별 제한을 걸 주소. 프록시, 내부망 같은 사설 주소에는 걸지 않음. 모든 접속자가 프록시 주소 하나로
        // 보이는데 거기에 걸면 전체가 막히기 때문
        std::string limitedAddress;

        if (!forwardedAddress.empty())
        {
            std::ostringstream address;
            address << forwardedAddress << " (via " << peer << ')';
            displayAddress = address.str();
        }

        if (m_maxConnectionsPerAddress > 0)
        {
            if (!forwardedAddress.empty())
            {
                const boost::asio::ip::address forwarded = boost::asio::ip::make_address(forwardedAddress, ec);

                if (!ec && !isPrivateAddress(forwarded))
                {
                    limitedAddress = forwardedAddress;
                }
            }
            else if (!ec && !isPrivateAddress(peer.address()))
            {
                limitedAddress = peer.address().to_string();
            }
        }

        if (!limitedAddress.empty())
        {
            const auto count = m_countsByAddress.find(limitedAddress);

            if (count != m_countsByAddress.end() && count->second >= m_maxConnectionsPerAddress)
            {
                refuse(std::move(socket), "Too many connections from " + limitedAddress);
                return;
            }
        }

        const Connection::ConnectionId id = m_nextId++;
        auto connection = std::make_shared<StreamConnection<Stream>>(
            std::move(socket), m_events, id, m_options,
            [this](Connection::ConnectionId closedId) { removeConnection(closedId); }, std::move(displayAddress));

        m_connections.emplace(id, connection);

        if (!limitedAddress.empty())
        {
            ++m_countsByAddress[limitedAddress];
            m_limitedAddresses.emplace(id, std::move(limitedAddress));
        }

        engineLogDebug("Connection ", id, " added (", m_connections.size(), " connected)");

        connection->start();
    }

    template <typename Stream>
    void ConnectionRegistry<Stream>::refuse(Socket socket, const std::string &reason)
    {
        ++m_options.stats->refusedConnections;
        ++m_refusedSinceLog;
        const auto now = std::chrono::steady_clock::now();

        if (now - m_lastRefusalLog >= std::chrono::seconds(1))
        {
            engineLogWarning(reason, ", refused ", m_refusedSinceLog, " connection(s)");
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

        if (const auto limited = m_limitedAddresses.find(id); limited != m_limitedAddresses.end())
        {
            const auto count = m_countsByAddress.find(limited->second);

            if (count != m_countsByAddress.end() && --count->second == 0)
            {
                m_countsByAddress.erase(count);
            }

            m_limitedAddresses.erase(limited);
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
