#pragma once

#include "realtimenet/client/ClientSettings.hpp"
#include "realtimenet/network/Connection.hpp"
#include "realtimenet/network/DisconnectReason.hpp"
#include "realtimenet/network/PacketDispatcher.hpp"
#include "realtimenet/utility/Log.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

namespace realtimenet
{
    class ClientSession;
    class MainEventQueue;
    class NetworkThread;
    class PacketRouter;
    class ReconnectTimer;
    class ServerConnection;

    struct DisconnectInfo
    {
        // 서버가 알리지 않고 끊었으면 없음
        std::optional<DisconnectReason> reason;
        bool willReconnect = false;
    };

    // run()을 부른 스레드(메인 스레드)가 루프를 돌며 연결 이벤트, 응용 훅, onUpdate()를 처리함
    // 소켓 송수신과 하트비트는 네트워크 스레드가 맡고, 결과는 메인 스레드로 넘김
    // registerHandler()는 파생 클래스 생성자에서 run() 전에 호출
    // 패킷 핸들러에서 예외가 나면 연결을 끊음. 그 밖에서 잡히지 않은 예외는 로그를 남기고 abort()하여 덤프를 남김
    // 연결이 끊기면 reconnectMaxDelay에 따라 다시 접속하고, 세션이 있었으면 이어 감
    class Client
    {
    public:
        virtual ~Client();

        Client(const Client &) = delete;
        Client &operator=(const Client &) = delete;

        // 설정이 틀리거나 처음 접속에 실패하면 1 반환
        // quit()이 불리면 세션이 있을 때 Logout을 보내고 닫은 뒤 0 반환
        int run();

        // 어느 스레드에서든 호출 가능. 메인 루프가 지금 틱을 마치고 끝남
        void quit();

    protected:
        // configPath는 설정 파일 경로. 비어 있으면 실행 파일 옆의 client-config.jsonc
        // protocolVersion은 응용 프로토콜 버전. 서버와 다르면 서버가 VersionMismatch로 끊음
        Client(std::string configPath, std::uint16_t protocolVersion);

        // handler(const T&)는 메인 스레드에서 호출
        // 패킷은 네트워크 스레드에서 읽고 검사하며, 잘못된 패킷이면 핸들러를 부르지 않고 연결을 끊음
        template <typename T, typename Handler> bool registerHandler(Handler handler)
        {
            static_assert(std::is_invocable_v<Handler &, const T &>, "Handler must be callable as handler(const T&)");

            auto sharedHandler = std::make_shared<Handler>(std::move(handler));
            return addPacketDispatcher(T::id,
                                       [this, sharedHandler](const std::shared_ptr<Connection> &, PacketReader &body) {
                                           auto packet = std::make_shared<T>();

                                           if (!detail::readPacket(body, *packet))
                                           {
                                               return false;
                                           }

                                           postToMain([this, sharedHandler, packet] {
                                               runPacketHandler(T::id, [&] { (*sharedHandler)(*packet); });
                                           });
                                           return true;
                                       });
        }

        // 네트워크를 열기 직전에 불림. 실패할 수 있는 준비는 run()을 부르기 전에 끝내야 함
        virtual void onStart() {}

        // run()이 설정 파일을 읽은 뒤(onStart()부터) 부를 수 있음
        const ClientSettings &getSettings() const
        {
            return *m_settings;
        }

        // 아래 훅은 모두 메인 스레드에서 호출
        // 첫 접속 뒤 tickInterval마다 불림
        virtual void onUpdate() {}

        // 다시 접속할 때마다 onConnected부터 다시 불림
        virtual void onConnected() {}

        virtual void onDisconnected(const DisconnectInfo &) {}

        // 재접속했고 이전 세션이 이어짐
        virtual void onSessionResumed() {}

        // 재접속했지만 세션이 이미 끝나 로그인부터 다시 해야 함
        virtual void onSessionLost() {}

        // 어느 스레드에서든 호출 가능. 연결이 없으면 버림
        void send(const PacketBase &packet);

        // 메인 스레드에서 호출
        bool isConnected() const;

    private:
        enum class ConnectionState
        {
            Disconnected, // 접속하지 않았고 재접속도 기다리지 않음
            Connecting,
            Connected,
            WaitingReconnect,
        };

        // 아래는 따로 적지 않으면 메인 스레드에서만 호출

        // 이미 실행했거나 설정이 틀리면 false
        bool canRun() const;

        // 네트워크 스레드를 시작하고 접속 결과를 기다림. 처음 접속은 실패해도 다시 시도하지 않음
        bool connectFirst();

        // quit()이 불릴 때까지 이벤트를 처리하고 tickInterval마다 onUpdate()를 부름
        void runMainLoop();

        // Logout을 보내고 연결과 네트워크 스레드를 정리함
        void shutdown();

        // 부품 생성이나 처음 접속에 실패했을 때 정리하고 run()의 반환값을 돌려줌
        int stopWithError();

        // 실패하면 이유를 출력하고 false. 로그를 시작하기 전이라 표준 오류로 출력
        bool loadSettings();

        // 지원하지 않는 transport면 false
        bool createComponents();

        // 연결을 닫고 남은 작업이 끝날 때까지 기다림
        void stopNetworkThread();

        // ClientHello와 재접속 토큰을 보내고 응용에 알림
        void handleConnected();

        // 재접속 시도가 실패함
        void handleConnectFailed();

        // 다시 접속할지 정하고 응용에 알림. 다시 붙을 수 없는 이유면 세션 토큰을 지움
        void handleDisconnected(std::optional<DisconnectReason> reason);

        bool shouldReconnect(std::optional<DisconnectReason> reason) const;

        // 재접속할 시각이 됐으면 시도함
        void reconnectIfDue(std::chrono::steady_clock::time_point now);

        bool addPacketDispatcher(std::uint16_t id, detail::PacketDispatcher dispatcher);

        // 핸들러가 예외를 던지면 로그를 남기고 연결을 끊음
        void runPacketHandler(std::uint16_t packetId, const std::function<void()> &handle);

        // 어느 스레드에서든 호출 가능. 메인 루프가 다음에 깨어날 때 실행
        void postToMain(std::function<void()> event);

    private:
        // 멈춘 뒤 남은 핸들러가 다른 멤버를 잡고 있을 수 있어 가장 나중에 소멸
        std::unique_ptr<NetworkThread> m_networkThread;
        // 네트워크 스레드가 메인 스레드에 넘긴 일
        std::unique_ptr<MainEventQueue> m_mainEvents;
        std::unique_ptr<PacketRouter> m_packetRouter;
        const std::string m_configPath;
        // run()이 읽음
        std::optional<ClientSettings> m_settings;
        const std::uint16_t m_protocolVersion;
        // 아래 둘은 위의 멤버를 참조하고, m_session은 m_serverConnection도 참조하므로 순서를 지켜야 함
        std::unique_ptr<ServerConnection> m_serverConnection;
        std::unique_ptr<ClientSession> m_session;
        std::atomic<bool> m_quitRequested{false};

        // 아래는 메인 스레드에서만 사용
        // run()을 한 번만 실행하고, 실행한 뒤에는 핸들러를 등록하지 못하게 함
        bool m_started = false;
        ConnectionState m_connectionState = ConnectionState::Disconnected;
        std::unique_ptr<ReconnectTimer> m_reconnectTimer;
        // onConnected()를 부른 연결이 아직 있음. onDisconnected()와 짝을 맞춤
        bool m_connectionAnnounced = false;
    };
} // namespace realtimenet
