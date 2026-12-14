// 클라이언트 설정. C++ ClientSettings에 해당
// 브라우저는 WebSocket만 쓰므로 transport, host, port 대신 url 하나를 받음

export interface ClientSettings {
    // 예: ws://127.0.0.1:12345
    url: string;
    // ClientHello에 싣는 응용 프로토콜 버전(uint16). 서버와 다르면 서버가 VersionMismatch로 끊음
    protocolVersion: number;
    // 이 시간 안에 접속하지 못하면 실패. 기본 5
    connectTimeoutSeconds?: number;
    // 끊기면 이 값까지 늘려 가며 기다렸다가 다시 접속함. 0이면 다시 접속하지 않음. 기본 30
    reconnectMaxDelaySeconds?: number;
}

// 기본값을 채우고 밀리초로 바꾼 설정
export interface ResolvedClientSettings {
    readonly url: string;
    readonly protocolVersion: number;
    readonly connectTimeoutMs: number;
    readonly reconnectMaxDelayMs: number;
}

export function resolveClientSettings(settings: ClientSettings): ResolvedClientSettings {
    if (
        !Number.isInteger(settings.protocolVersion) ||
        settings.protocolVersion < 0 ||
        settings.protocolVersion > 0xffff
    ) {
        throw new RangeError('protocolVersion must be a uint16');
    }

    return {
        url: settings.url,
        protocolVersion: settings.protocolVersion,
        connectTimeoutMs: (settings.connectTimeoutSeconds ?? 5) * 1000,
        reconnectMaxDelayMs: (settings.reconnectMaxDelaySeconds ?? 30) * 1000,
    };
}
