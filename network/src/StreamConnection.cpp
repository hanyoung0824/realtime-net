#include "realtimenet/network/StreamConnection.hpp"

#include "realtimenet/network/TcpStream.hpp"
#include "realtimenet/network/WebSocketStream.hpp"
#include "realtimenet/utility/EngineLog.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <sstream>

namespace asio = boost::asio;
using asio::ip::tcp;

namespace realtimenet
{
    namespace
    {
        constexpr std::size_t receiveBufferSize = 64 * 1024;
    }

    template <typename Stream>
    StreamConnection<Stream>::StreamConnection(Socket socket, std::shared_ptr<const ConnectionEvents> events,
                                               ConnectionId id, ConnectionOptions options, CloseCallback onClosed,
                                               std::string address)
        : m_socket(std::move(socket)), m_events(std::move(events)), m_id(id), m_address(std::move(address)),
          m_options(options), m_closeTimer(m_socket.get_executor()), m_onClosed(std::move(onClosed)),
          m_receiveBuffer(receiveBufferSize)
    {
        if (m_address.empty())
        {
            boost::system::error_code ec;
            std::ostringstream peer;
            peer << Stream::lowestLayer(m_socket).remote_endpoint(ec);
            m_address = peer.str();
        }

        Stream::configure(m_socket);
    }

    template <typename Stream> StreamConnection<Stream>::~StreamConnection()
    {
        engineLogDebug("Connection destroyed: ", m_address);
    }

    template <typename Stream> void StreamConnection<Stream>::start()
    {
        engineLogInfo("Connected (", Stream::name, "): ", m_address);

        m_events->onConnected(this->shared_from_this());

        // onConnected에서 close()했어도 상대가 끊는 것을 알아야 하므로 읽기는 시작함
        if (m_state != State::Closed)
        {
            startRead();
        }
    }

    template <typename Stream> void StreamConnection<Stream>::send(std::shared_ptr<const Buffer> data)
    {
        if (m_state != State::Open || !data)
        {
            return;
        }

        if (m_options.sendQueueLimit && m_queuedBytes + data->size() > *m_options.sendQueueLimit)
        {
            static thread_local LogThrottle throttle;
            engineLogThrottled(throttle, LogLevel::Warning, "Send queue over ", *m_options.sendQueueLimit / 1024,
                               "KB for ", m_address, ", resetting");
            ++m_options.stats->sendQueueResets;
            reset();
            return;
        }

        m_queuedBytes += data->size();
        m_options.stats->recordSendQueue(m_queuedBytes);
        m_pendingPackets.push_back(OutgoingPacket{std::move(data)});

        if (m_writingPackets.empty())
        {
            startWrite();
        }
    }

    template <typename Stream> void StreamConnection<Stream>::close()
    {
        State expected = State::Open;

        if (!m_state.compare_exchange_strong(expected, State::Closing))
        {
            return;
        }

        if (m_options.closeTimeout.count() == 0)
        {
            abort();
            return;
        }

        m_closeTimer.expires_after(m_options.closeTimeout);
        m_closeTimer.async_wait([self = this->shared_from_this()](const boost::system::error_code &ec) {
            if (ec || self->m_state == State::Closed)
            {
                return;
            }

            static thread_local LogThrottle throttle;
            engineLogThrottled(throttle, LogLevel::Warning, "Close timed out for ", self->m_address, ", resetting");
            self->reset();
        });

        if (m_writingPackets.empty())
        {
            closeSend();
        }
    }

    template <typename Stream> void StreamConnection<Stream>::abort()
    {
        finish(SocketClose::Shutdown);
    }

    template <typename Stream> void StreamConnection<Stream>::reset()
    {
        if (m_state == State::Closed)
        {
            return;
        }

        m_state = State::Closing;
        // 브로드캐스트처럼 연결 목록을 도는 중에 불릴 수 있어, 그 목록을 바꾸는 onDisconnected는 나중에 부름
        asio::post(m_socket.get_executor(), [self = this->shared_from_this()] { self->finish(SocketClose::Reset); });
    }

    template <typename Stream> void StreamConnection<Stream>::finish(SocketClose how)
    {
        if (m_state == State::Closed)
        {
            return;
        }

        m_state = State::Closed;
        m_closeTimer.cancel();

        // WebSocket도 아래의 TCP 소켓을 바로 닫음. Close 프레임을 주고받는 정상 종료는 closeSend()가 맡음
        tcp::socket &socket = Stream::lowestLayer(m_socket);
        boost::system::error_code ec;

        if (how == SocketClose::Reset)
        {
            // linger 0으로 닫으면 커널 송신 버퍼에 남은 데이터를 버리고 RST를 보냄. 받지 않는 상대에게 버퍼를 묶어 두지
            // 않음
            socket.set_option(tcp::socket::linger(true, 0), ec);
        }
        else
        {
            socket.shutdown(tcp::socket::shutdown_both, ec);
        }

        socket.close(ec);

        m_events->onDisconnected(this->shared_from_this());

        if (m_onClosed)
        {
            m_onClosed(m_id);
        }
    }

    template <typename Stream> void StreamConnection<Stream>::startRead()
    {
        asio::mutable_buffer freeSpace = asio::buffer(m_receiveBuffer) + m_receivedLength;
        Stream::asyncReadSome(m_socket, freeSpace,
                              [self = this->shared_from_this()](const boost::system::error_code &ec,
                                                                std::size_t length) { self->onRead(ec, length); });
    }

    template <typename Stream>
    void StreamConnection<Stream>::onRead(const boost::system::error_code &ec, std::size_t length)
    {
        if (m_state == State::Closed)
        {
            return;
        }

        if (ec)
        {
            if (m_state == State::Closing)
            {
                engineLogDebug("Closed: ", m_address);
            }
            else if (Stream::isClosedByPeer(ec))
            {
                engineLogInfo("Disconnected by peer: ", m_address);
            }
            else if (ec != asio::error::operation_aborted)
            {
                static thread_local LogThrottle throttle;
                engineLogThrottled(throttle, LogLevel::Warning, "Read error from ", m_address, ": ", ec.message());
            }

            abort();
            return;
        }

        m_options.stats->bytesIn += length;

        // 닫는 중에는 상대가 끊을 때까지 받은 데이터를 처리하지 않고 버림
        if (m_state == State::Closing)
        {
            m_receivedLength = 0;
            startRead();
            return;
        }

        m_receivedLength += length;

        const std::optional<std::size_t> result = m_events->onReceive(
            this->shared_from_this(), std::span<const std::uint8_t>(m_receiveBuffer.data(), m_receivedLength));

        if (m_state == State::Closed)
        {
            return;
        }

        if (m_state == State::Closing)
        {
            m_receivedLength = 0;
            startRead();
            return;
        }

        if (!result)
        {
            static thread_local LogThrottle throttle;
            engineLogThrottled(throttle, LogLevel::Warning, "Invalid data from ", m_address, ", aborting");
            abort();
            return;
        }

        const std::size_t processed = *result;

        if (processed > m_receivedLength)
        {
            engineLogError("Receive handler processed more bytes than received from ", m_address, ", aborting");
            abort();
            return;
        }

        // 처리한 게 없으면 건너뜀. std::copy는 같은 자리로 복사 불가
        if (processed > 0)
        {
            std::copy(m_receiveBuffer.begin() + processed, m_receiveBuffer.begin() + m_receivedLength,
                      m_receiveBuffer.begin());
            m_receivedLength -= processed;
        }

        if (m_receivedLength == m_receiveBuffer.size())
        {
            static thread_local LogThrottle throttle;
            engineLogThrottled(throttle, LogLevel::Warning, "Receive buffer full from ", m_address, ", aborting");
            abort();
            return;
        }

        startRead();
    }

    template <typename Stream> void StreamConnection<Stream>::startWrite()
    {
        // 쌓인 패킷을 한 번의 쓰기로 묶어 시스템 호출 수를 줄임. 맞바꾸기만 하므로 패킷을 옮기지 않음
        // 전체 크기는 sendQueueLimit이 막고, 시스템 호출 한 번에 넘기는 개수는 Asio가 OS 한도에 맞춰 나눔
        // WebSocket은 묶음 하나가 메시지 하나가 됨
        std::swap(m_pendingPackets, m_writingPackets);

        // 쓰기 작업은 버퍼 목록을 값으로 복사해 두므로, vector 대신 가리키기만 하는 span으로 넘김
        Stream::asyncWrite(m_socket, std::span<const OutgoingPacket>(m_writingPackets),
                           [self = this->shared_from_this()](const boost::system::error_code &ec, std::size_t length) {
                               self->onWrite(ec, length);
                           });
    }

    template <typename Stream>
    void StreamConnection<Stream>::onWrite(const boost::system::error_code &ec, std::size_t length)
    {
        if (m_state == State::Closed)
        {
            return;
        }

        if (ec)
        {
            if (ec != asio::error::operation_aborted)
            {
                static thread_local LogThrottle throttle;
                engineLogThrottled(throttle, LogLevel::Warning, "Write error to ", m_address, ": ", ec.message());
            }

            abort();
            return;
        }

        m_options.stats->packetsOut += m_writingPackets.size();
        m_options.stats->bytesOut += length;
        m_queuedBytes -= length;
        m_options.stats->recordSendQueue(m_queuedBytes);
        m_writingPackets.clear();

        if (!m_pendingPackets.empty())
        {
            startWrite();
        }
        else if (m_state == State::Closing)
        {
            closeSend();
        }
    }

    template <typename Stream> void StreamConnection<Stream>::closeSend()
    {
        // 끝나는 것은 진행 중인 읽기가 알려 주므로 결과는 보지 않음. 그때까지 연결을 살려 둠
        Stream::asyncCloseSend(m_socket, [self = this->shared_from_this()](const boost::system::error_code &) {});
    }

    template class StreamConnection<TcpStream>;
    template class StreamConnection<WebSocketStream>;
} // namespace realtimenet
