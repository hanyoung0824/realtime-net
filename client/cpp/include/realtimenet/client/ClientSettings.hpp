#pragma once

#include "realtimenet/network/TransportType.hpp"
#include "realtimenet/utility/LogSettings.hpp"

#include <nlohmann/json_fwd.hpp>

#include <chrono>
#include <filesystem>
#include <string>

namespace realtimenet
{
    // Client 생성자에 넘기는 네트워크 설정. 응용은 getSettings()로 읽을 수 있음
    // 하트비트는 서버가 접속 직후 알려 주는 값을 씀
    // 설정 파일에서만 만들 수 있음(fromFile). 읽을 때 검사를 마치므로 만들어진 값은 항상 올바름
    // 아래 초깃값이 기본값이며, 설정 파일에는 바꿀 값만 적으면 됨
    struct ClientSettings
    {
        TransportType transport = TransportType::Tcp;
        // IP 주소나 도메인 이름
        std::string host = "127.0.0.1";
        unsigned short port = 12345;
        // close() 후 남은 데이터를 보내고 상대가 끊기를 기다리는 최대 시간. 0이면 바로 닫음
        std::chrono::seconds closeTimeout{5};
        // 이 시간 안에 접속하지 못하면 실패. 이름 풀이(DNS)도 포함
        std::chrono::seconds connectTimeout{5};
        // 연결이 끊기면 1, 2, 4초…로 늘려 가며 이 값까지 기다렸다가 다시 접속함. 0이면 다시 접속하지 않음
        std::chrono::seconds reconnectMaxDelay{30};
        // run()의 메인 루프가 onUpdate()를 부르는 간격. 네트워크 이벤트는 이보다 빨리 처리됨
        std::chrono::milliseconds tickInterval{50};
        LogSettings log;

        // 파일의 "network"와 "log" 영역을 읽고 검사함. 다른 최상위 키는 응용 몫이라 보지 않음
        // 실패하면 "경로: 이유"를 담은 std::runtime_error
        static ClientSettings fromFile(const std::filesystem::path &path);

    private:
        ClientSettings() = default;

        // 실패하면 std::runtime_error (메시지에 경로 없음)
        static ClientSettings fromJson(const nlohmann::json &file);

        // 틀리면 이유를 담은 std::invalid_argument를 던짐
        void validate() const;
    };
} // namespace realtimenet
