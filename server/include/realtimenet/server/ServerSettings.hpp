#pragma once

#include "realtimenet/network/HeartbeatSettings.hpp"
#include "realtimenet/network/TransportType.hpp"
#include "realtimenet/utility/LogSettings.hpp"

#include <nlohmann/json_fwd.hpp>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>

namespace realtimenet
{
    struct SessionSettings
    {
        // 연결이 끊긴 세션을 재접속을 위해 남겨 두는 시간. 0이면 끊기는 즉시 끝냄
        std::chrono::seconds resumeTimeout{30};

        // 틀리면 이유를 담은 std::invalid_argument를 던짐
        void validate() const;
    };

    // Server 생성자에 넘기는 네트워크 설정. 응용은 getSettings()로 읽을 수 있음
    // 설정 파일에서만 만들 수 있음(fromFile). 읽을 때 검사를 마치므로 만들어진 값은 항상 올바름
    // 아래 초깃값이 기본값이며, 설정 파일에는 바꿀 값만 적으면 됨
    struct ServerSettings
    {
        TransportType transport = TransportType::Tcp;
        unsigned short port = 12345;
        HeartbeatSettings heartbeat;
        SessionSettings session;
        // close() 후 남은 데이터를 보내고 상대가 끊기를 기다리는 최대 시간. 0이면 바로 닫음
        std::chrono::seconds closeTimeout{5};
        // 연결 하나에 아직 보내지 못한 바이트의 상한. 받는 쪽이 따라오지 못해 넘으면 그 연결을 끊음
        std::size_t sendQueueLimit = 1024 * 1024;
        // 연결 하나가 초당 보낼 수 있는 패킷 수. 1초 분량까지는 몰아서 보내도 되며 넘으면 그 연결을 끊음
        double receivePacketsPerSecond = 100;
        // 서버 상태를 network 로그에 남기는 간격. 0이면 남기지 않음
        std::chrono::seconds statsInterval{60};
        // 접속한 뒤 이 시간 안에 로그인(세션 시작)하지 않으면 끊음. 0이면 제한하지 않음
        std::chrono::seconds loginTimeout{30};
        // 동시에 받을 수 있는 연결 수. 넘으면 새 연결에 ServerFull을 알리고 바로 닫음
        std::size_t maxConnections = 10000;
        // 동시에 진행할 수 있는 핸드셰이크(접속 후 WebSocket 업그레이드까지) 수. 넘으면 새 소켓을 바로 닫음
        std::size_t maxPendingHandshakes = 1000;
        // 한 주소(IP)에서 동시에 받을 수 있는 연결 수. 넘으면 ServerFull로 거절. 0이면 제한하지 않음
        // 여러 사람이 IP 하나를 같이 쓰는 곳(학교, PC방, 모바일 통신사)이 있으므로 넉넉하게 둠
        std::size_t maxConnectionsPerAddress = 0;
        // WebSocket 전용. 앞단 리버스 프록시가 접속자 IP를 넣어 주는 머리글(예: X-Real-IP). 비어 있으면 보지 않음
        // 상대가 사설 주소(같은 머신, 도커 망, 내부망)일 때만 믿으며, 값은 IP 주소 하나여야 함
        // 서버 포트가 프록시를 거치지 않고 외부에 열려 있으면 켜지 말 것
        std::string realIpHeader;
        LogSettings log;

        // 파일의 "network"와 "log" 영역을 읽고 검사함. 다른 최상위 키는 응용 몫이라 보지 않음
        // 실패하면 "경로: 이유"를 담은 std::runtime_error
        static ServerSettings fromFile(const std::filesystem::path &path);

    private:
        ServerSettings() = default;

        // 실패하면 std::runtime_error (메시지에 경로 없음)
        static ServerSettings fromJson(const nlohmann::json &file);

        // 틀리면 이유를 담은 std::invalid_argument를 던짐. 하위 설정도 함께 검사
        void validate() const;
    };
} // namespace realtimenet
