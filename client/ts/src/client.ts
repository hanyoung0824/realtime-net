// 서버에 붙는 클라이언트. C++ Client에 해당하고, 같은 규칙으로 동작함
//   - 접속하면 ClientHello를 먼저 보내고, ServerHello로 받은 간격마다 Ping을 보냄 (ServerConnection)
//   - timeout 동안 아무것도 받지 못하면 끊고 다시 접속함
//   - 로그인하면 서버가 재접속 토큰을 주고, 끊겼다 다시 붙으면 그 토큰으로 세션을 이어 감 (ClientSession)
//   - 끊기면 1, 2, 4초…로 늘려 가며 reconnectMaxDelaySeconds까지 기다렸다가 다시 접속함 (ReconnectTimer)
// C++은 상속해서 onConnected 같은 가상 함수를 덮어쓰고, TS는 같은 이름의 콜백 속성에 함수를 넣음
// C++에는 네트워크 스레드와 메인 이벤트 큐가 있지만, 브라우저는 스레드가 하나라 필요 없음

import { resolveClientSettings, type ClientSettings, type ResolvedClientSettings } from './client-settings.js';
import { ClientSession } from './client-session.js';
import { canReconnectAfter, DisconnectReason } from './control.js';
import { PacketError, readBody, serialize, type PacketType } from './packet.js';
import { ReconnectTimer } from './reconnect-timer.js';
import { ServerConnection } from './server-connection.js';

export interface DisconnectInfo {
    // 서버가 알리지 않고 끊겼으면 없음
    reason?: DisconnectReason;
    willReconnect: boolean;
}

type State = 'idle' | 'connecting' | 'connected' | 'waitingReconnect' | 'closed';

type PacketDispatcher = (body: Uint8Array) => void;

export class Client {
    // 다시 접속할 때마다 onConnected부터 다시 불림
    onConnected?: () => void;
    onDisconnected?: (info: DisconnectInfo) => void;
    // 재접속했고 이전 세션이 이어짐. 로그인 상태가 그대로임
    onSessionResumed?: () => void;
    // 재접속했지만 세션이 이미 끝나 로그인부터 다시 해야 함
    onSessionLost?: () => void;

    private readonly settings: ResolvedClientSettings;
    private readonly connection: ServerConnection;
    private readonly session: ClientSession;
    private readonly reconnectTimer: ReconnectTimer;
    private readonly dispatchers = new Map<number, PacketDispatcher>();

    private state: State = 'idle';
    // onConnected를 부른 연결이 아직 있음. onDisconnected와 짝을 맞춤
    private announced = false;
    private firstConnect: { resolve: () => void; reject: (error: Error) => void } | null = null;

    constructor(settings: ClientSettings) {
        this.settings = resolveClientSettings(settings);
        this.connection = new ServerConnection(this.settings, {
            onConnected: () => this.handleConnected(),
            onConnectFailed: (message) => this.handleConnectFailed(message),
            onDisconnected: (reason) => this.handleDisconnected(reason),
            onError: (message) => this.fail(message),
            onPacket: (id, body) => this.dispatch(id, body),
        });
        this.session = new ClientSession(
            this.connection,
            () => this.onSessionResumed?.(),
            () => this.onSessionLost?.(),
        );
        this.reconnectTimer = new ReconnectTimer(this.settings.reconnectMaxDelayMs);
    }

    // 받은 패킷마다 handler를 부름. connect() 전에 등록
    // 등록하지 않은 id를 받거나 형식이 틀리면 연결을 끊음(서버와 같은 규칙)
    registerHandler<T>(type: PacketType<T>, handler: (packet: T) => void): void {
        if (this.dispatchers.has(type.id)) {
            throw new Error(`a handler for packet id ${type.id} is already registered`);
        }

        this.dispatchers.set(type.id, (body) => handler(readBody(type, body)));
    }

    // 새로 접속. 실패하면 reject하고 저절로 다시 시도하지는 않음
    // 아직 접속한 적 없거나, 접속에 실패했거나, 다시 접속하지 않고 닫혔을 때(quit(), LoginTimeout 등) 부를 수 있음
    // 새 접속이라 이전 세션은 이어 가지 않음
    connect(): Promise<void> {
        if (!this.canConnect) {
            return Promise.reject(new Error('already connected or reconnecting'));
        }

        this.session.clear();
        this.reconnectTimer.reset();

        return new Promise((resolve, reject) => {
            this.firstConnect = { resolve, reject };
            this.open();
        });
    }

    // 연결이 없으면 버림
    send<T>(type: PacketType<T>, value: T): void {
        this.connection.send(serialize(type, value));
    }

    // 세션이 있으면 Logout을 보내고 닫음. 다시 접속하지 않음
    quit(): void {
        if (this.state === 'closed') {
            return;
        }

        this.session.logout();
        this.state = 'closed';
        this.reconnectTimer.cancel();
        this.session.clear();
        this.firstConnect?.reject(new Error('closed before connecting'));
        this.firstConnect = null;
        this.connection.close(1000);
        this.handleDisconnected(this.connection.disconnectReason);
    }

    // connect()를 부를 수 있음. 연결 중이거나 다시 접속하려고 기다리는 중이면 false
    get canConnect(): boolean {
        return this.state === 'idle' || this.state === 'closed';
    }

    get isConnected(): boolean {
        return this.state === 'connected';
    }

    // 로그인해서 서버에 세션이 있음
    get hasSession(): boolean {
        return this.session.exists;
    }

    private open(): void {
        this.state = 'connecting';
        this.connection.connect();
    }

    private handleConnected(): void {
        this.state = 'connected';
        this.reconnectTimer.reset();
        this.session.resume();
        this.announced = true;
        this.firstConnect?.resolve();
        this.firstConnect = null;
        this.onConnected?.();
    }

    private handleConnectFailed(message: string): void {
        if (this.state !== 'connecting') {
            return;
        }

        if (this.firstConnect) {
            this.state = 'idle';
            this.firstConnect.reject(new Error(`${this.settings.url}: ${message}`));
            this.firstConnect = null;
            return;
        }

        this.scheduleReconnect();
    }

    // 연결이 끊겼거나 이쪽에서 끊음. 다시 접속할지 정하고 응용에 알림
    private handleDisconnected(reason: DisconnectReason | undefined): void {
        const reconnectable = reason === undefined || canReconnectAfter(reason);
        const willReconnect = this.state === 'connected' && reconnectable && this.reconnectTimer.enabled;

        if (!reconnectable) {
            this.session.clear();
        }

        if (this.state === 'connected') {
            this.state = willReconnect ? 'waitingReconnect' : 'closed';
        }

        if (this.announced) {
            this.announced = false;
            this.onDisconnected?.({ reason, willReconnect });
        }

        if (willReconnect) {
            this.scheduleReconnect();
        }
    }

    private scheduleReconnect(): void {
        this.state = 'waitingReconnect';
        this.reconnectTimer.startNext(() => {
            if (this.state === 'waitingReconnect') {
                this.open();
            }
        });
    }

    private dispatch(id: number, body: Uint8Array): void {
        const dispatcher = this.dispatchers.get(id);

        if (!dispatcher) {
            throw new PacketError(`unknown packet id ${id}`);
        }

        dispatcher(body);
    }

    // 형식이 틀린 패킷, 핸들러 예외, 하트비트 시간 초과. 끊고 다시 접속함
    private fail(message: string): void {
        if (this.state !== 'connected') {
            return;
        }

        console.error(`[realtime-net] ${message}, closing the connection`);
        this.connection.close();
        this.handleDisconnected(this.connection.disconnectReason);
    }
}
