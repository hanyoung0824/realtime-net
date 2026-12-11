#pragma once

#include "ConnectionRegistry.hpp"
#include "Listener.hpp"
#include "ServerTransport.hpp"
#include "realtimenet/network/ConnectionEvents.hpp"
#include "realtimenet/network/ConnectionOptions.hpp"

#include <boost/asio.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace realtimenet
{
    // TCP 접속을 받아 Stream의 핸드셰이크를 거친 뒤 연결로 만듦. Stream은 TcpStream이나 WebSocketStream
    template <typename Stream> class StreamServerTransport final : public ServerTransport
    {
    public:
        StreamServerTransport(boost::asio::any_io_executor executor, unsigned short port,
                              ConnectionOptions connectionOptions, Admission admission, CanAccept canAccept,
                              std::shared_ptr<const ConnectionEvents> events);

        StreamServerTransport(const StreamServerTransport &) = delete;
        StreamServerTransport &operator=(const StreamServerTransport &) = delete;

        bool start() override;

        void stopAccepting() override;

        void closeAll(std::shared_ptr<const Connection::Buffer> farewell, std::function<void()> onAllClosed) override;

    private:
        void handshake(boost::asio::ip::tcp::socket socket);

    private:
        const std::size_t m_maxPendingHandshakes;
        const std::string m_realIpHeader;
        // 핸드셰이크 중인 소켓 수. 아직 연결이 아니라 maxConnections에 들어가지 않으므로 따로 셈
        std::size_t m_pendingHandshakes = 0;
        ConnectionRegistry<Stream> m_connectionRegistry;
        Listener m_listener;
    };

    struct TcpStream;
    struct WebSocketStream;

    using TcpServerTransport = StreamServerTransport<TcpStream>;
    using WebSocketServerTransport = StreamServerTransport<WebSocketStream>;
} // namespace realtimenet
