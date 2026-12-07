#pragma once

#include "ConnectionRegistry.hpp"
#include "Listener.hpp"
#include "ServerTransport.hpp"
#include "realtimenet/network/internal/ConnectionEvents.hpp"
#include "realtimenet/network/internal/ConnectionOptions.hpp"

#include <boost/asio.hpp>

#include <functional>
#include <memory>

namespace realtimenet
{
    // TCP 접속을 받아 Stream의 핸드셰이크를 거친 뒤 연결로 만듦. Stream은 TcpStream이나 WebSocketStream
    template <typename Stream> class StreamServerTransport final : public ServerTransport
    {
    public:
        StreamServerTransport(boost::asio::any_io_executor executor, unsigned short port,
                              ConnectionOptions connectionOptions, CanAccept canAccept,
                              std::shared_ptr<const ConnectionEvents> events);

        StreamServerTransport(const StreamServerTransport &) = delete;
        StreamServerTransport &operator=(const StreamServerTransport &) = delete;

        bool start() override;

        void stopAccepting() override;

        void closeAll(std::shared_ptr<const Connection::Buffer> farewell, std::function<void()> onAllClosed) override;

    private:
        void handshake(boost::asio::ip::tcp::socket socket);

    private:
        ConnectionRegistry<Stream> m_connectionRegistry;
        Listener m_listener;
    };

    struct TcpStream;
    struct WebSocketStream;

    using TcpServerTransport = StreamServerTransport<TcpStream>;
    using WebSocketServerTransport = StreamServerTransport<WebSocketStream>;
} // namespace realtimenet
