// @realtime-net/client: 브라우저에서 realtime-net 서버에 붙는 클라이언트. C++ 클라이언트(client/cpp)와 파일이 짝을 이룸
//   client.ts             Client: 접속, 패킷 핸들러, 재접속 판단, 콜백         (C++ Client)
//   client-settings.ts    ClientSettings: 주소, 접속 제한 시간, 재접속 최대 대기 (C++ ClientSettings)
//   server-connection.ts  WebSocket 연결 하나, 접속 인사, 하트비트, 끊김 알림   (C++ ServerConnection)
//   client-session.ts     재접속 토큰과 세션 이어 붙이기                       (C++ ClientSession)
//   reconnect-timer.ts    다시 접속하기 전에 기다리는 시간                     (C++ ReconnectTimer)
//   packet.ts             패킷 형식                                          (C++ packet/ 모듈)
//   control.ts            제어 패킷, 끊김 이유                                (C++ network/의 ControlPackets, DisconnectReason)
export * from './packet.js';
export { DisconnectReason, canReconnectAfter, networkProtocolVersion } from './control.js';
export type { ClientSettings } from './client-settings.js';
export * from './client.js';
