#pragma once

#include "realtimenet/network/Connection.hpp"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace realtimenet
{
    // 접속 수락과 연결 관리를 맡는 전송 계층. 프로토콜마다 구현을 둠
    // 이벤트 루프는 Server가 소유하고 넘겨줌. 모든 함수는 네트워크 스레드에서 호출
    class ServerTransport
    {
    public:
        // 새 소켓을 받아도 되는지. false면 ServerFull을 알리고 닫음
        using CanAccept = std::function<bool(std::size_t connectionCount)>;

        // 접속을 받아들이는 기준. ServerSettings의 같은 이름 항목
        struct Admission
        {
            std::size_t maxPendingHandshakes = 1000;
            // 0이면 제한 없음. 사설 주소(프록시, 내부망)에는 걸지 않음
            std::size_t maxConnectionsPerAddress = 0;
            // 비어 있으면 머리글을 보지 않음
            std::string realIpHeader;
        };

        virtual ~ServerTransport() = default;

        virtual bool start() = 0;

        virtual void stopAccepting() = 0;

        // 모든 연결에 farewell을 보내고 close()하며 이후 들어오는 연결은 받지 않음
        // 연결이 모두 닫히면 onAllClosed를 한 번 부름. 연결이 없으면 바로 부름
        virtual void closeAll(std::shared_ptr<const Connection::Buffer> farewell,
                              std::function<void()> onAllClosed) = 0;
    };
} // namespace realtimenet
