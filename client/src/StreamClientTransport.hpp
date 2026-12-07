#pragma once

#include "ClientTransport.hpp"
#include "realtimenet/network/internal/ConnectionEvents.hpp"
#include "realtimenet/network/internal/ConnectionOptions.hpp"
#include "realtimenet/network/internal/StreamConnection.hpp"

#include <boost/asio.hpp>

#include <memory>
#include <string>

namespace realtimenet
{
    // TCP로 접속한 뒤 Stream의 핸드셰이크를 거쳐 연결로 만듦. Stream은 TcpStream이나 WebSocketStream
    template <typename Stream> class StreamClientTransport final : public ClientTransport
    {
    public:
        StreamClientTransport(boost::asio::any_io_executor executor, ConnectionOptions connectionOptions);

        StreamClientTransport(const StreamClientTransport &) = delete;
        StreamClientTransport &operator=(const StreamClientTransport &) = delete;

        void connect(const std::string &host, unsigned short port, std::chrono::seconds timeout,
                     std::shared_ptr<const ConnectionEvents> events, ConnectResult onResult) override;

        void send(std::shared_ptr<const Connection::Buffer> data) override;

        void close() override;

    private:
        class ConnectAttempt;

        boost::asio::any_io_executor m_executor;
        const ConnectionOptions m_connectionOptions;
        // 아래는 네트워크 스레드에서만 사용
        // 접속 시도가 끝나면 저절로 비워짐
        std::weak_ptr<ConnectAttempt> m_connectAttempt;
        std::shared_ptr<StreamConnection<Stream>> m_connection;
        Connection::ConnectionId m_nextConnectionId = 1;
    };

    struct TcpStream;
    struct WebSocketStream;

    using TcpClientTransport = StreamClientTransport<TcpStream>;
    using WebSocketClientTransport = StreamClientTransport<WebSocketStream>;
} // namespace realtimenet
