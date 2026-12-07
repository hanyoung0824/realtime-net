#include "StreamServerTransport.hpp"

#include "realtimenet/network/internal/TcpStream.hpp"
#include "realtimenet/network/internal/WebSocketStream.hpp"
#include "realtimenet/utility/internal/EngineLog.hpp"

#include <chrono>

namespace asio = boost::asio;
using asio::ip::tcp;

namespace realtimenet
{
    namespace
    {
        // 접속한 뒤 핸드셰이크(WebSocket 업그레이드 요청)를 마쳐야 하는 시간
        constexpr std::chrono::seconds handshakeTimeout{10};
    } // namespace

    template <typename Stream>
    StreamServerTransport<Stream>::StreamServerTransport(asio::any_io_executor executor, unsigned short port,
                                                         ConnectionOptions connectionOptions, CanAccept canAccept,
                                                         std::shared_ptr<const ConnectionEvents> events)
        : m_connectionRegistry(std::move(events), connectionOptions, std::move(canAccept)),
          m_listener(std::move(executor), tcp::endpoint(tcp::v4(), port))
    {
    }

    template <typename Stream> bool StreamServerTransport<Stream>::start()
    {
        if (!m_listener.open())
        {
            return false;
        }

        m_listener.start([this](tcp::socket socket) { handshake(std::move(socket)); });

        engineLogInfo("Server listening on ", m_listener.getEndpoint(), " (", Stream::name, ")");
        return true;
    }

    template <typename Stream> void StreamServerTransport<Stream>::stopAccepting()
    {
        m_listener.close();
    }

    template <typename Stream>
    void StreamServerTransport<Stream>::closeAll(std::shared_ptr<const Connection::Buffer> farewell,
                                                 std::function<void()> onAllClosed)
    {
        m_connectionRegistry.closeAll(std::move(farewell), std::move(onAllClosed));
    }

    template <typename Stream> void StreamServerTransport<Stream>::handshake(tcp::socket socket)
    {
        // 핸드셰이크 중인 소켓은 아직 연결이 아니라 목록에 없음. 서버 종료 중에 끝나면 목록이 받지 않고 닫음
        // 종료가 끝나 이벤트 루프가 멈추면 끝나지 않은 핸드셰이크는 소켓과 함께 버려짐
        auto pending = std::make_shared<typename Stream::Socket>(std::move(socket));
        Stream::asyncAccept(*pending, handshakeTimeout, [this, pending](const boost::system::error_code &ec) {
            if (ec)
            {
                boost::system::error_code ignored;
                engineLogDebug(Stream::name, " handshake failed from ",
                               Stream::lowestLayer(*pending).remote_endpoint(ignored), ": ", ec.message());
                return;
            }

            m_connectionRegistry.addConnection(std::move(*pending));
        });
    }

    template class StreamServerTransport<TcpStream>;
    template class StreamServerTransport<WebSocketStream>;
} // namespace realtimenet
