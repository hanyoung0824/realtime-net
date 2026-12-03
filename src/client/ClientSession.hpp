#pragma once

#include "realtimenet/network/packet/PacketReader.hpp"

#include <functional>
#include <string>

namespace realtimenet
{
    class MainEventQueue;
    class PacketRouter;
    class ServerConnection;

    // 로그인하면 서버가 주는 재접속 토큰을 보관하고, 재접속했을 때 세션을 이어 감
    // 세션 패킷은 네트워크 스레드에서 검사하고, 결과는 mainEvents로 넘겨 메인 스레드에서 처리함
    // 생성자에 넘긴 객체들은 이 객체보다 오래 살아야 함
    class ClientSession
    {
    public:
        using Handler = std::function<void()>;

        // 두 핸들러는 메인 스레드에서 불림. onLost는 서버에서 세션이 이미 끝나 이어 가지 못했을 때
        ClientSession(PacketRouter &router, ServerConnection &connection, MainEventQueue &mainEvents, Handler onResumed,
                      Handler onLost);

        ClientSession(const ClientSession &) = delete;
        ClientSession &operator=(const ClientSession &) = delete;

        // 아래 셋은 메인 스레드에서 호출. 세션이 없으면 아무것도 하지 않음
        // 이어 가 달라고 서버에 요청함. 결과는 onResumed나 onLost로 알림
        void resume();

        // 재접속을 기다리지 말고 바로 끝내 달라고 서버에 알림
        void logout();

        // 서버에 알리지 않고 토큰만 지움
        void clear();

    private:
        // 아래는 네트워크 스레드에서 호출
        bool handleStarted(PacketReader &body);

        bool handleResumed(PacketReader &body);

        bool handleResumeFailed(PacketReader &body);

    private:
        ServerConnection &m_connection;
        MainEventQueue &m_mainEvents;
        const Handler m_onResumed;
        const Handler m_onLost;
        // 메인 스레드에서만 사용. 비어 있으면 세션 없음
        std::string m_token;
    };
} // namespace realtimenet
