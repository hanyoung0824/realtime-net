#include "ServerTransportFactory.hpp"

#include "StreamServerTransport.hpp"
#include "realtimenet/network/TcpStream.hpp"
#include "realtimenet/network/WebSocketStream.hpp"

namespace realtimenet
{
    std::unique_ptr<ServerTransport> makeServerTransport(boost::asio::any_io_executor executor,
                                                         const ServerSettings &settings,
                                                         std::shared_ptr<const ConnectionEvents> events,
                                                         std::shared_ptr<NetworkStats> stats,
                                                         ServerTransport::CanAccept canAccept)
    {
        const ConnectionOptions connectionOptions{settings.closeTimeout, settings.sendQueueLimit, std::move(stats)};
        ServerTransport::Admission admission{settings.maxPendingHandshakes, settings.maxConnectionsPerAddress,
                                             settings.realIpHeader};

        switch (settings.transport)
        {
            case TransportType::Tcp:
                return std::make_unique<TcpServerTransport>(std::move(executor), settings.port, connectionOptions,
                                                            std::move(admission), std::move(canAccept),
                                                            std::move(events));

            case TransportType::WebSocket:
                return std::make_unique<WebSocketServerTransport>(std::move(executor), settings.port, connectionOptions,
                                                                  std::move(admission), std::move(canAccept),
                                                                  std::move(events));
        }

        return nullptr;
    }
} // namespace realtimenet
