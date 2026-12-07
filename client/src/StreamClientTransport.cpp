#include "StreamClientTransport.hpp"

#include "realtimenet/network/internal/TcpStream.hpp"
#include "realtimenet/network/internal/WebSocketStream.hpp"
#include "realtimenet/utility/internal/EngineLog.hpp"

#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace asio = boost::asio;
using asio::ip::tcp;

namespace realtimenet
{
    // 이름 풀이 → 연결 → 핸드셰이크를 timeout 안에 한 번 시도함. 진행 중인 비동기 작업들이 잡고 있다가 끝나면 사라짐
    template <typename Stream>
    class StreamClientTransport<Stream>::ConnectAttempt
        : public std::enable_shared_from_this<StreamClientTransport<Stream>::ConnectAttempt>
    {
    public:
        using Socket = typename Stream::Socket;
        using ConnectedHandler = std::function<void(Socket socket)>;
        using FailedHandler = std::function<void()>;

        ConnectAttempt(const asio::any_io_executor &executor, std::string host, unsigned short port,
                       ConnectedHandler onConnected, FailedHandler onFailed)
            : m_resolver(executor), m_socket(executor), m_timer(executor), m_host(std::move(host)), m_port(port),
              m_onConnected(std::move(onConnected)), m_onFailed(std::move(onFailed))
        {
        }

        void start(std::chrono::seconds timeout)
        {
            m_timer.expires_after(timeout);
            m_timer.async_wait([self = this->shared_from_this()](const boost::system::error_code &ec) {
                if (!ec)
                {
                    self->cancel("timed out");
                }
            });

            m_resolver.async_resolve(m_host, std::to_string(m_port),
                                     [self = this->shared_from_this()](const boost::system::error_code &ec,
                                                                       const tcp::resolver::results_type &endpoints) {
                                         self->onResolved(ec, endpoints);
                                     });
        }

        // 진행 중인 단계를 취소해 그 단계가 오류로 끝나게 함
        void cancel(const std::string &reason)
        {
            m_cancelReason = reason;
            m_resolver.cancel();
            boost::system::error_code ignored;
            Stream::lowestLayer(m_socket).close(ignored);
        }

    private:
        void onResolved(const boost::system::error_code &ec, const tcp::resolver::results_type &endpoints)
        {
            // 취소와 이름 풀이 완료가 겹치면 ec 없이 올 수 있음. 이어서 접속하면 닫은 소켓이 다시 열림
            if (ec || !m_cancelReason.empty())
            {
                fail(ec.message());
                return;
            }

            asio::async_connect(
                Stream::lowestLayer(m_socket), endpoints,
                [self = this->shared_from_this()](const boost::system::error_code &connectError,
                                                  const tcp::endpoint &) { self->onConnected(connectError); });
        }

        void onConnected(const boost::system::error_code &ec)
        {
            // 취소와 연결 완료가 거의 동시에 일어나면 ec 없이 올 수 있음
            if (ec || !m_cancelReason.empty())
            {
                fail(ec.message());
                return;
            }

            Stream::asyncHandshake(m_socket, m_host, m_port,
                                   [self = this->shared_from_this()](const boost::system::error_code &handshakeError) {
                                       self->onHandshaken(handshakeError);
                                   });
        }

        void onHandshaken(const boost::system::error_code &ec)
        {
            if (ec || !m_cancelReason.empty())
            {
                fail(ec.message());
                return;
            }

            m_timer.cancel();
            m_onConnected(std::move(m_socket));
        }

        void fail(const std::string &reason)
        {
            m_timer.cancel();
            engineLogWarning("Failed to connect to ", m_host, ':', m_port, " (", Stream::name,
                             "): ", m_cancelReason.empty() ? reason : m_cancelReason);
            m_onFailed();
        }

    private:
        tcp::resolver m_resolver;
        Socket m_socket;
        asio::steady_timer m_timer;
        const std::string m_host;
        const unsigned short m_port;
        const ConnectedHandler m_onConnected;
        const FailedHandler m_onFailed;
        // 비어 있으면 취소되지 않음
        std::string m_cancelReason;
    };

    template <typename Stream>
    StreamClientTransport<Stream>::StreamClientTransport(asio::any_io_executor executor,
                                                         ConnectionOptions connectionOptions)
        : m_executor(std::move(executor)), m_connectionOptions(connectionOptions)
    {
    }

    template <typename Stream>
    void StreamClientTransport<Stream>::connect(const std::string &host, unsigned short port,
                                                std::chrono::seconds timeout,
                                                std::shared_ptr<const ConnectionEvents> events, ConnectResult onResult)
    {
        asio::post(m_executor, [this, host, port, timeout, events = std::move(events), onResult = std::move(onResult)] {
            const auto onConnected = [this, events, onResult](typename Stream::Socket socket) {
                m_connection = std::make_shared<StreamConnection<Stream>>(std::move(socket), events,
                                                                          m_nextConnectionId++, m_connectionOptions);
                m_connection->start();
                onResult(true);
            };
            const auto onFailed = [onResult] { onResult(false); };
            const auto attempt = std::make_shared<ConnectAttempt>(m_executor, host, port, onConnected, onFailed);
            m_connectAttempt = attempt;
            attempt->start(timeout);
        });
    }

    template <typename Stream> void StreamClientTransport<Stream>::send(std::shared_ptr<const Connection::Buffer> data)
    {
        asio::post(m_executor, [this, data = std::move(data)] {
            if (m_connection)
            {
                m_connection->send(data);
            }
        });
    }

    template <typename Stream> void StreamClientTransport<Stream>::close()
    {
        asio::post(m_executor, [this] {
            if (const std::shared_ptr<ConnectAttempt> attempt = m_connectAttempt.lock())
            {
                attempt->cancel("canceled");
            }

            if (m_connection)
            {
                m_connection->close();
            }
        });
    }

    template class StreamClientTransport<TcpStream>;
    template class StreamClientTransport<WebSocketStream>;
} // namespace realtimenet
