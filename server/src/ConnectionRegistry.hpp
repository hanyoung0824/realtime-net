#pragma once

#include "ServerTransport.hpp"
#include "realtimenet/network/internal/ConnectionEvents.hpp"
#include "realtimenet/network/internal/ConnectionOptions.hpp"
#include "realtimenet/network/internal/StreamConnection.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>

namespace realtimenet
{
    // 연결 객체의 목록과 수명을 관리함. 핸드셰이크를 마친 소켓으로 연결을 만들고, 닫히면 목록에서 빼고, 서버 종료 때
    // 모두 닫음. Stream은 TcpStream이나 WebSocketStream
    // 연결별 단계, 수신 제한, 하트비트는 ConnectionManager가 봄. 네트워크 스레드에서만 사용
    template <typename Stream> class ConnectionRegistry
    {
    public:
        using Socket = typename Stream::Socket;

        ConnectionRegistry(std::shared_ptr<const ConnectionEvents> events, ConnectionOptions options,
                           ServerTransport::CanAccept canAccept);

        ConnectionRegistry(const ConnectionRegistry &) = delete;
        ConnectionRegistry &operator=(const ConnectionRegistry &) = delete;

        void addConnection(Socket socket);

        // 모든 연결에 farewell을 보내고 close()함. 이후 들어오는 소켓은 바로 닫음
        // 이미 닫는 중인 연결은 farewell을 보내지 않음. 연결이 모두 닫히면 onAllClosed를 부름. 한 번만 처리함
        void closeAll(std::shared_ptr<const Connection::Buffer> farewell, std::function<void()> onAllClosed);

        // closeAll()이 불린 뒤로 false
        bool isOpen() const
        {
            return m_state == State::Open;
        }

    private:
        enum class State
        {
            Open,    // 연결을 받는 중
            Closing, // closeAll()이 불림. 남은 연결이 닫히기를 기다림
            Closed,  // 모두 닫혔고 onAllClosed를 부름
        };

        void removeConnection(Connection::ConnectionId id);

        void notifyIfAllClosed();

        // 받지 않을 소켓에 ServerFull을 알리고 닫음. 경고 로그는 1초에 한 번으로 묶음
        void refuse(Socket socket);

    private:
        const std::shared_ptr<const ConnectionEvents> m_events;
        const ConnectionOptions m_options;
        const ServerTransport::CanAccept m_canAccept;
        std::uint64_t m_refusedSinceLog = 0;
        std::chrono::steady_clock::time_point m_lastRefusalLog;
        State m_state = State::Open;
        std::function<void()> m_onAllClosed;
        std::unordered_map<Connection::ConnectionId, std::shared_ptr<StreamConnection<Stream>>> m_connections;
        Connection::ConnectionId m_nextId = 1;
    };
} // namespace realtimenet
