#pragma once

#include "realtimenet/network/Connection.hpp"
#include "realtimenet/network/ConnectionEvents.hpp"
#include "realtimenet/network/ConnectionOptions.hpp"

#include <boost/asio.hpp>

#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace realtimenet
{
    // 바이트 스트림 위의 연결. Stream은 TcpStream이나 WebSocketStream이며 소켓을 다루는 방법만 다름
    // 구현은 StreamConnection.cpp에 있고 두 Stream으로 명시적 인스턴스화함
    // 반드시 std::make_shared로 생성. Stream의 핸드셰이크를 마친 소켓을 받음
    template <typename Stream>
    class StreamConnection final : public Connection, public std::enable_shared_from_this<StreamConnection<Stream>>
    {
    public:
        using Socket = typename Stream::Socket;
        using CloseCallback = std::function<void(ConnectionId id)>;

    public:
        // address는 로그와 getAddress()에 쓸 주소. 비어 있으면 소켓의 상대 주소(IP:포트)
        StreamConnection(Socket socket, std::shared_ptr<const ConnectionEvents> events, ConnectionId id,
                         ConnectionOptions options, CloseCallback onClosed = {}, std::string address = {});
        ~StreamConnection() override;

        void start();

        using Connection::send;

        // 보내지 못한 데이터가 sendQueueLimit을 넘으면 보내지 않고 연결을 끊음
        void send(std::shared_ptr<const Buffer> data) override;

        void close() override;

        // 남은 데이터를 버리고 바로 닫음. 오류나 잘못된 데이터처럼 기다릴 이유가 없을 때 씀
        void abort();

        // abort()에 더해 커널에 남은 데이터까지 버리고 RST로 끊음
        void reset() override;

        bool isClosed() const override
        {
            return m_state != State::Open;
        }
        ConnectionId getId() const override
        {
            return m_id;
        }
        const std::string &getAddress() const override
        {
            return m_address;
        }

    private:
        // 보낼 패킷 하나. 바이트를 소유하고, 쓰기 작업이 버퍼 목록으로 읽을 때는 (주소, 길이)로 바뀜
        // 바이트는 복사하지 않으므로 브로드캐스트 버퍼를 여러 연결이 함께 씀
        struct OutgoingPacket
        {
            std::shared_ptr<const Buffer> data;

            operator boost::asio::const_buffer() const
            {
                return boost::asio::buffer(*data);
            }
        };

        enum class State
        {
            Open,    // 주고받는 중
            Closing, // close()나 reset()이 불림. 더 보내지 않고 받은 것은 버림
            Closed,  // 소켓을 닫고 onDisconnected까지 마침
        };

        // 소켓을 닫는 방법. Shutdown은 FIN을 보내고 닫고, Reset은 커널에 남은 데이터까지 버리고 RST를 보냄
        enum class SocketClose
        {
            Shutdown,
            Reset,
        };

        void startRead();

        void onRead(const boost::system::error_code &ec, std::size_t length);

        void startWrite();

        void onWrite(const boost::system::error_code &ec, std::size_t length);

        // 보낼 것이 끝났음을 알림(TCP는 FIN, WebSocket은 Close 프레임). 상대도 끊으면 읽기가 오류로 끝나 Closed가 됨
        void closeSend();

        // 소켓을 닫고 onDisconnected와 onClosed를 부름. 한 번만 처리함
        void finish(SocketClose how);

    private:
        Socket m_socket;
        const std::shared_ptr<const ConnectionEvents> m_events;
        const ConnectionId m_id;
        std::string m_address;
        // 바꾸는 것은 네트워크 스레드뿐이지만 isClosed()는 어느 스레드에서나 읽으므로 atomic
        std::atomic<State> m_state{State::Open};
        const ConnectionOptions m_options;
        boost::asio::steady_timer m_closeTimer;

        CloseCallback m_onClosed;

        Buffer m_receiveBuffer;
        std::size_t m_receivedLength = 0;
        // 보내려고 기다리는 패킷. 쓰는 중인 묶음이 있을 때만 쌓이고, 쓰기를 시작할 때 m_writingPackets와 맞바꿈
        std::vector<OutgoingPacket> m_pendingPackets;
        // 지금 한 번의 쓰기로 보내는 중인 묶음. 쓰기 작업이 버퍼 목록으로 그대로 읽으므로 끝날 때까지 건드리지 않음
        std::vector<OutgoingPacket> m_writingPackets;
        // 대기 중인 것과 쓰는 중인 것을 합친, 아직 보내지 못한 바이트
        std::size_t m_queuedBytes = 0;
    };

    struct TcpStream;
    struct WebSocketStream;

    using TcpConnection = StreamConnection<TcpStream>;
    using WebSocketConnection = StreamConnection<WebSocketStream>;
} // namespace realtimenet
