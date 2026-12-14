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
utility/             설정, 로그
packet/              패킷 정의와 읽기, 쓰기 (응용 protocol이 씀)
network/             연결, 전송 방식(TcpStream, WebSocketStream), 하트비트
server/              접속 수락, 연결 목록, 접속 제한, 세션
client/
├── cpp/             C++ 클라이언트: 접속, 재접속, 이벤트 큐
└── ts/              브라우저 클라이언트 (TypeScript, @realtime-net/client). C++ 클라이언트와 파일이 짝을 이룸
tests/               테스트용 채팅 서버를 띄워 엔진 동작을 확인하는 시나리오 테스트 (Python). TS 클라이언트 테스트는 client/ts/tests/
└── app/             시나리오 테스트가 쓰는 채팅 서버, 콘솔 클라이언트
```

모듈 폴더마다 헤더를 공개 범위별로 세 칸에 나눕니다.

| 칸 | 누가 볼 수 있나 | include 예 |
|---|---|---|
| `include/realtimenet/<모듈>/` | 응용 (타깃 `realtimenet::<모듈>`을 링크하면) | `"realtimenet/server/Session.hpp"` |
| `internal/realtimenet/<모듈>/` | 엔진의 다른 모듈 (`realtime_net_<모듈>_internal`을 링크하면) | `"realtimenet/network/StreamConnection.hpp"` |
| `src/` | 같은 모듈의 소스만 | `"SessionManager.hpp"` |

서버만 링크한 응용에는 클라이언트 헤더와 엔진 내부 헤더가 include 경로에 없어서 include하면 바로 컴파일 오류가 납니다.
`src/` 밖의 헤더는 항상 전체 경로로 include하므로 include 줄만 봐도 어느 모듈의 헤더인지 알 수 있습니다.

전송 방식의 차이는 `network/internal/realtimenet/network/TcpStream.hpp`와 `WebSocketStream.hpp`에만 있고,
연결과 전송 계층은 이 둘을 템플릿 인자로 받아 같은 코드를 씁니다.

## 패킷 형식

```
| size (2바이트) | id (2바이트) | body (size - 4 바이트) |
```

`size`는 헤더를 포함한 전체 길이이고 모든 정수와 실수는 little-endian입니다. 본문에는 uint16, uint64, int32(2의 보수), float32(IEEE 754), 문자열(UTF-8 바이트 길이 uint16 뒤에 바이트)을 씁니다. id 0은 엔진 제어 패킷입니다.
WebSocket에서는 같은 바이트를 바이너리 메시지에 담아 보내며, 받는 쪽은 메시지 경계와 상관없이 이어 붙여 나눕니다.

브라우저 쪽 구현은 `client/ts/`(`@realtime-net/client`)이고, C++ 클라이언트(`client/cpp/`)와 파일이 짝을 이룹니다.

| C++ (`client/cpp/`) | TS (`client/ts/src/`) | 하는 일 |
|---|---|---|
| `Client` | `client.ts` (`Client`) | 접속, 패킷 핸들러(`registerHandler`), 재접속 판단, 콜백, `quit()` |
| `ClientSettings` | `client-settings.ts` | 주소, 접속 제한 시간, 재접속 최대 대기. TS는 WebSocket만 써서 `url` 하나 |
| `ServerConnection` | `server-connection.ts` | 연결 하나: 접속 인사, 하트비트, 서버의 끊김 알림 |
| `ClientSession` | `client-session.ts` | 재접속 토큰, 세션 이어 붙이기, Logout |
| `ReconnectTimer` | `reconnect-timer.ts` | 1, 2, 4초…로 늘어나는 재접속 대기 |
| `packet/` 모듈 | `packet.ts` | 패킷 형식(읽기, 쓰기, `definePacket`, 받은 바이트를 패킷으로 나누는 `PacketSplitter`) |
| `network/`의 ControlPackets, DisconnectReason | `control.ts` | 제어 패킷, 끊김 이유 |
| `StreamClientTransport`, `NetworkThread`, `MainEventQueue` | 없음 | 브라우저는 WebSocket 하나에 스레드도 하나라 필요 없음 |

C++은 상속해서 `onConnected` 같은 가상 함수를 덮어쓰고, TS는 같은 이름의 콜백 속성에 함수를 넣습니다. 패킷 형식이나 제어 패킷, 하트비트, 재접속 규칙을 바꾸면 두 클라이언트를 함께 고치고 `cd client/ts && npm install && npm test`로 확인합니다. 응용은 이 폴더를 소스로 가져다 씁니다(TS 경로 별칭 `@realtime-net/client`가 `client/ts/src/index.ts`를 가리키게 함).

TS 테스트는 두 가지입니다.

- `packet.test.ts`, `client.test.ts`: 서버 없이 가짜 WebSocket과 가짜 타이머로 돌립니다. 패킷 형식, 접속 인사, 하트비트, 재접속 간격, 세션 이어 붙이기, 끊김 이유별 동작, `quit()`를 확인합니다
- `server.test.ts`: 빌드한 테스트 채팅 서버를 WebSocket으로 띄워 실제로 접속합니다. 채팅(C++ 서버와 같은 패킷 형식), 버전 불일치, 하트비트, 로그인 제한 시간, 서버 가득 참, 네트워크 단절 뒤 재접속(중간 TCP 프록시로 끊음), 세션 만료 뒤 다시 로그인, Logout, 서버 종료(Windows 제외)를 확인합니다. 서버 경로가 없으면 건너뜁니다

```sh
cmake --build --preset linux-debug --target test_app_server
cd client/ts && REALTIME_NET_TEST_SERVER=../../build/linux-debug/tests/app/server/server npm test
```

테스트용 채팅 패킷의 TS 정의는 `client/ts/tests/support/chat-protocol.ts`에 있습니다. `tests/app/protocol`을 바꾸면 같이 바꿉니다.

## 빌드

CMake(3.25 이상), C++20 컴파일러, vcpkg를 씁니다. 의존성(vcpkg가 설치): Boost.Asio, Boost.Beast, nlohmann-json, spdlog

응용 프로젝트에서 `add_subdirectory()`로 추가한 뒤, 서버는 `realtimenet::server`, 클라이언트는 `realtimenet::client`,
패킷 정의만 필요한 쪽은 `realtimenet::packet`을 링크합니다.

이 저장소를 직접 빌드하면 테스트도 함께 빌드됩니다. `add_subdirectory()`로 가져가면 기본으로 꺼지며,
`REALTIME_NET_BUILD_TESTS`로 바꿀 수 있습니다.

```
export VCPKG_ROOT=<vcpkg 설치 경로>
cmake --preset linux-debug
cmake --build --preset linux-debug
ctest --test-dir build/linux-debug
```

Windows에서는 `windows` 프리셋(Visual Studio 2026)과 `windows-debug` 빌드 프리셋을 씁니다.
시나리오 테스트는 Python 3가 있으면 등록되고, 같은 시나리오를 TCP와 WebSocket으로 각각 돌립니다.

## 설정 파일

서버와 클라이언트는 설정 파일(JSONC, `//` 주석 가능)을 읽습니다. 인자로 경로를 주지 않으면 실행 파일 옆의
`server-config.jsonc`, `client-config.jsonc`를 읽습니다. 모든 항목에 기본값이 있어 바꿀 값만 적으면 되고,
`"network"`, `"log"` 안에 모르는 키가 있으면 오타로 보고 시작하지 않습니다. 다른 최상위 키는 응용이 씁니다.

```jsonc
{
	"network": {
		"transport": "tcp",              // "tcp" 또는 "websocket". 클라이언트와 같아야 함
		"port": 12345,
		"heartbeat": { "intervalSeconds": 10, "timeoutSeconds": 30 },  // 0이면 끔. 서버와 클라이언트가 서로 Ping을 보냄
		"session": { "resumeTimeoutSeconds": 30 },                     // 끊긴 세션을 재접속용으로 남겨 두는 시간
		"closeTimeoutSeconds": 5,        // 닫을 때 남은 데이터를 보내며 기다리는 최대 시간
		"sendQueueLimitKB": 1024,        // 연결당 못 보낸 데이터 상한. 넘으면 끊음
		"receiveLimit": { "packetsPerSecond": 100 },                   // 연결당 초당 받는 패킷 상한. 넘으면 끊음
		"statsIntervalSeconds": 60,      // 서버 상태 로그 간격. 0이면 끔
		"loginTimeoutSeconds": 30,       // 접속 후 로그인까지 기다리는 시간. 0이면 제한 없음
		"maxConnections": 10000,
		"maxPendingHandshakes": 1000,    // 동시에 진행할 수 있는 핸드셰이크 수. 넘으면 새 소켓을 바로 닫음
		"maxConnectionsPerAddress": 0,   // IP 하나의 동시 연결 수. 0이면 제한 없음. 사설 주소(프록시, 내부망)에는 걸지 않음
		"realIpHeader": ""               // WebSocket 전용. 앞단 프록시가 접속자 IP를 넣는 머리글(예: "X-Real-IP")
	},
	// "network"는 realtime-net, "app"은 응용 로그. 빼면 콘솔에 info부터. 적으면 적은 출력만 씀
	// level: debug, info, warning, error
	"log": {
		"network": { "console": { "level": "info" } },
		"app": {
			"console": { "level": "info" },
			"file": { "level": "debug", "path": "logs/app.log", "maxSizeMB": 10, "maxFiles": 5 }  // 기본은 파일 없음
		}
	}
}
```

리버스 프록시 뒤에서는 서버가 보는 상대 주소가 모두 프록시 주소입니다. `realIpHeader`를 켜면 상대가 사설 주소
(같은 머신, 도커 망, 내부망)일 때만 그 머리글의 IP 하나를 접속자 주소로 씁니다. 로그에는 `203.0.113.5 (via 172.18.0.3:51234)`처럼
남고, `maxConnectionsPerAddress`도 이 주소로 셉니다. 프록시가 머리글을 접속자 IP로 **덮어쓰도록** 설정해야 하며(Caddy는
`header_up X-Real-IP {client_ip}`), 서버 포트가 프록시를 거치지 않고 외부에 열려 있으면 켜지 않습니다.
`maxConnectionsPerAddress`는 학교, PC방, 모바일 통신사처럼 여러 사람이 IP 하나를 같이 쓰는 곳이 있으므로 넉넉하게(예: 30) 둡니다.

패킷 핸들러에서 난 예외는 그 연결만 끊고, 타이머(`addTimer`)와 `post()`로 넘긴 작업에서 난 예외는 로그만 남기고 서버는 계속 돕니다.
그 밖에서 잡히지 않은 예외는 로그를 남기고 `abort()`해 덤프를 남깁니다.

로그는 별도 스레드가 큐(8,192칸)에서 꺼내 씁니다. 출력이 막혀 큐가 차면 서버를 멈추지 않고 오래된 로그부터 버리며,
버린 개수는 서버 상태 로그의 `logs dropped`에 남습니다. 연결마다 반복되는 경고와 오류(수신 속도 초과, 하트비트 시간 초과 등)는
같은 종류를 1초에 한 번만 남기고, 그사이 생략한 개수를 `(N similar suppressed)`로 붙입니다.

클라이언트의 `"network"`는 `transport`, `host`("127.0.0.1"), `port`(12345), `closeTimeoutSeconds`(5),
`connectTimeoutSeconds`(5), `reconnectMaxDelaySeconds`(30, 0이면 재접속 안 함), `tickIntervalMs`(50, `onUpdate()` 간격)입니다.
하트비트는 서버가 접속 직후 알려 주는 값을 씁니다.

## 테스트용 채팅 앱 실행

시나리오 테스트가 쓰는 채팅 서버와 클라이언트를 직접 띄워 볼 수 있습니다.
빌드하면 각 실행 파일 옆에 설정 파일(포트 12345, TCP)이 복사됩니다.

```
build/linux-debug/tests/app/server/server
build/linux-debug/tests/app/client/client      # 터미널마다 하나씩 띄워 닉네임을 입력하고 채팅
```

이 엔진으로 만든 응용 예제와 부하 테스트는 [metaverse-engine](https://github.com/hanyoung0824/metaverse-engine)에 있습니다.

## 계획

- WebTransport 전송과 손실을 허용하는 전송(데이터그램). 이동처럼 최신 값만 중요한 데이터는 데이터그램으로,
  나머지는 신뢰 전송으로 보내고, 브라우저는 WebTransport를 먼저 시도한 뒤 안 되면 WebSocket으로 접속
- 서버 TLS (`wss://`, HTTP/3)
