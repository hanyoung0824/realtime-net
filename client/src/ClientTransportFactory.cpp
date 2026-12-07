#include "ClientTransportFactory.hpp"

#include "StreamClientTransport.hpp"
#include "realtimenet/network/internal/TcpStream.hpp"
#include "realtimenet/network/internal/WebSocketStream.hpp"

namespace realtimenet
{
    std::unique_ptr<ClientTransport> makeClientTransport(boost::asio::any_io_executor executor,
                                                         const ClientSettings &settings)
    {
        // 클라이언트는 자기가 보낸 것만 쌓이고 서버가 멈추면 하트비트가 끊으므로 보낼 큐는 제한하지 않음
        const ConnectionOptions connectionOptions{settings.closeTimeout, std::nullopt};

        switch (settings.transport)
        {
            case TransportType::Tcp:
                return std::make_unique<TcpClientTransport>(std::move(executor), connectionOptions);

            case TransportType::WebSocket:
                return std::make_unique<WebSocketClientTransport>(std::move(executor), connectionOptions);
        }

        return nullptr;
    }
} // namespace realtimenet
