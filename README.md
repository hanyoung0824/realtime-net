# realtime-net

Claude Code로 구현해 나가는 C++ 실시간 네트워크 엔진입니다.
서버와 클라이언트가 공통으로 쓰는 연결 관리, 세션, 재접속을 맡고, 응용은 패킷 처리만 작성합니다.

웹 브라우저에서 접속하는 메타버스 서버([metaverse-engine](https://github.com/hanyoung0824/metaverse-engine))의
네트워크 계층으로 쓰기 위해 만들고 있습니다.

## 기능

- **전송**: TCP, WebSocket(평문 `ws://`). 설정 파일의 `"transport"`로 고릅니다
- **세션**: 로그인하면 재접속 토큰을 발급하고, 연결이 끊겨도 정해진 시간 동안 세션을 남겨 이어 붙입니다
- **연결 관리**: 하트비트, 로그인 제한 시간, 최대 접속 수, 초당 수신 패킷 제한, 보내기 큐 상한
- **버전 확인**: 접속 직후 엔진과 응용의 프로토콜 버전을 맞춰 보고 다르면 이유를 알리고 끊습니다
- **정상 종료**: 끊는 이유를 알리고 남은 데이터를 보낸 뒤 닫습니다. 서버는 신호를 받으면 모든 연결을 정리하고 끝납니다
- **클라이언트**: 네트워크 스레드와 메인 루프를 분리하고, 끊기면 간격을 늘려 가며 다시 접속합니다

## 구조

```
include/realtimenet/ 공개 헤더 (응용이 include)
src/
├── utility/         설정, 로그
├── network/         패킷, 연결, 전송 방식(TcpStream, WebSocketStream), 하트비트
├── server/          접속 수락, 연결 목록, 접속 제한, 세션
└── client/          접속, 재접속, 이벤트 큐
examples/chat/       엔진으로 만든 채팅 서버, 콘솔 클라이언트, 부하 테스트
tests/               채팅 서버를 띄워 엔진 동작을 확인하는 시나리오 테스트 (Python)
```

전송 방식의 차이는 `src/network/TcpStream.hpp`와 `src/network/WebSocketStream.hpp`에만 있고,
연결과 전송 계층은 이 둘을 템플릿 인자로 받아 같은 코드를 씁니다.

## 패킷 형식

```
| size (2바이트) | id (2바이트) | body (size - 4 바이트) |
```

`size`는 헤더를 포함한 전체 길이이고 모든 정수는 little-endian입니다. id 0은 엔진 제어 패킷입니다.
WebSocket에서는 같은 바이트를 바이너리 메시지에 담아 보내며, 받는 쪽은 메시지 경계와 상관없이 이어 붙여 나눕니다.

## 빌드

CMake(3.25 이상), C++20 컴파일러, vcpkg를 씁니다. 의존성(vcpkg가 설치): Boost.Asio, Boost.Beast, nlohmann-json, spdlog

응용 프로젝트에서 `add_subdirectory()`로 추가한 뒤, 서버는 `realtimenet::server`, 클라이언트는 `realtimenet::client`,
패킷 정의만 필요한 쪽은 `realtimenet::packet`을 링크합니다.

이 저장소를 직접 빌드하면 예제와 테스트도 함께 빌드됩니다. `add_subdirectory()`로 가져가면 기본으로 꺼지며,
`REALTIME_NET_BUILD_EXAMPLES`, `REALTIME_NET_BUILD_TESTS`로 바꿀 수 있습니다.

```
export VCPKG_ROOT=<vcpkg 설치 경로>
cmake --preset linux-debug
cmake --build --preset linux-debug
ctest --test-dir build/linux-debug
```

Windows에서는 `windows` 프리셋(Visual Studio 2026)과 `windows-debug` 빌드 프리셋을 씁니다.
시나리오 테스트는 Python 3가 있으면 등록되고, 같은 시나리오를 TCP와 WebSocket으로 각각 돌립니다.

## 채팅 예제 실행

빌드하면 각 실행 파일 옆에 설정 파일이 복사됩니다. 인자를 주지 않으면 그 설정 파일(포트 12345, TCP)을 읽습니다.

```
build/linux-debug/examples/chat/server/server
build/linux-debug/examples/chat/client/client      # 터미널마다 하나씩 띄워 닉네임을 입력하고 채팅
```

WebSocket으로 바꾸려면 `server.json`과 `client.json`의 `"transport"`를 둘 다 `"websocket"`으로 바꿉니다.
부하 테스트는 수신 제한을 높인 설정으로 서버를 띄운 뒤 봇을 붙입니다.

```
build/linux-debug/examples/chat/server/server build/linux-debug/examples/chat/loadtest/loadtest-server.json
build/linux-debug/examples/chat/loadtest/loadtest --clients 100 --messages 50
```

## 계획

- 브라우저와 Node에서 쓰는 TypeScript 클라이언트 (`client-ts/`)
- WebTransport 전송과 손실을 허용하는 전송(데이터그램). 이동처럼 최신 값만 중요한 데이터는 데이터그램으로,
  나머지는 신뢰 전송으로 보내고, 브라우저는 WebTransport를 먼저 시도한 뒤 안 되면 WebSocket으로 접속
- 서버 TLS (`wss://`, HTTP/3)

## 저작권

Copyright (c) Hanyoung Choo. All rights reserved.

이 저장소의 코드는 포트폴리오 목적으로 공개하며, 사용, 복제, 수정, 배포를 허용하지 않습니다.
