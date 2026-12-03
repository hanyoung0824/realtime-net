#pragma once

#include <optional>
#include <string_view>

namespace realtimenet
{
    // 연결에 쓸 프로토콜. 구현이 추가되면 여기에 늘어남
    enum class TransportType
    {
        Tcp,
        // 평문 WebSocket(ws://). 패킷 형식은 TCP와 같고 바이너리 메시지에 담아 보냄
        WebSocket,
    };

    // 설정 파일에 쓸 수 있는 이름. 오류 메시지에 씀
    constexpr std::string_view transportTypeNames = "tcp, websocket";

    // 설정 파일의 이름("tcp", "websocket")을 바꿈. 모르는 이름이면 nullopt
    inline std::optional<TransportType> parseTransportType(std::string_view name)
    {
        if (name == "tcp")
        {
            return TransportType::Tcp;
        }

        if (name == "websocket")
        {
            return TransportType::WebSocket;
        }

        return std::nullopt;
    }
} // namespace realtimenet
