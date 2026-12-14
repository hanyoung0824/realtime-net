// 서버와의 연결. C++ ServerConnection에 해당
// WebSocket을 열고 닫으며, 접속 인사(ClientHello), 하트비트, 서버의 끊김 알림(Disconnect)을 처리함
// 세션 제어 패킷은 registerControl()로 등록한 쪽(ClientSession)에, 응용 패킷은 onPacket으로 Client에 넘김
// 다시 접속할 때마다 connect()로 새 소켓을 염. 브라우저와 Node(22 이상)의 전역 WebSocket을 씀

import type { ResolvedClientSettings } from './client-settings.js';
import { ControlType, DisconnectReason, endControl, makeControl, networkProtocolVersion } from './control.js';
import { controlPacketId, PacketError, PacketReader, PacketSplitter } from './packet.js';

export interface ServerConnectionEvents {
    // 연결됨. ClientHello는 이미 보냄
    onConnected(): void;
    // 연결되기 전에 실패함 (닫힘, 시간 초과)
    onConnectFailed(message: string): void;
    // 연결된 뒤 서버가 끊었거나 네트워크가 끊김. reason은 서버가 끊기 전에 알린 이유
    onDisconnected(reason: DisconnectReason | undefined): void;
    // 하트비트 시간 초과, 형식이 틀린 패킷, 응용 패킷 처리 중 예외. 끊을지는 Client가 정함
    onError(message: string): void;
    // 응용 패킷 하나
    onPacket(id: number, body: Uint8Array): void;
}

type ControlHandler = (reader: PacketReader) => void;

export class ServerConnection {
    private readonly splitter = new PacketSplitter();
    private readonly controlHandlers = new Map<ControlType, ControlHandler>();

    private socket: WebSocket | null = null;
    private connected = false;
    private connectTimer: ReturnType<typeof setTimeout> | null = null;
    private heartbeatTimer: ReturnType<typeof setInterval> | null = null;
    private lastReceiveTime = 0;
    private reason: DisconnectReason | undefined;

    constructor(
        private readonly settings: ResolvedClientSettings,
        private readonly events: ServerConnectionEvents,
    ) {}

    // 이 연결이 처리하지 않는 제어 패킷의 처리기. handler는 본문을 끝까지 읽어야 함(endControl)
    registerControl(type: ControlType, handler: ControlHandler): void {
        this.controlHandlers.set(type, handler);
    }

    // 서버가 끊기 전에 알린 이유. 다음 connect()까지 남음
    get disconnectReason(): DisconnectReason | undefined {
        return this.reason;
    }

    connect(): void {
        this.reason = undefined;
        this.splitter.clear();

        let socket: WebSocket;

        try {
            socket = new WebSocket(this.settings.url);
        } catch (error) {
            this.events.onConnectFailed(error instanceof Error ? error.message : String(error));
            return;
        }

        socket.binaryType = 'arraybuffer';
        this.socket = socket;

        this.connectTimer = setTimeout(() => {
            this.close();
            this.events.onConnectFailed('connect timed out');
        }, this.settings.connectTimeoutMs);

        socket.onopen = () => this.handleOpen();
        socket.onmessage = (event: MessageEvent) => this.handleMessage(event.data);
        socket.onclose = () => {
            const connected = this.connected;
            this.detach();

            if (connected) {
                this.events.onDisconnected(this.reason);
            } else {
                this.events.onConnectFailed('could not connect');
            }
        };
    }

    // 연결되어 있을 때만 보냄
    send(bytes: Uint8Array<ArrayBuffer>): void {
        if (this.connected && this.socket?.readyState === WebSocket.OPEN) {
            this.socket.send(bytes);
        }
    }

    // 소켓의 이벤트를 떼고 닫음. 닫히는 동안 오는 이벤트는 보지 않으므로 onDisconnected를 부르지 않음
    close(code?: number): void {
        const socket = this.socket;
        this.detach();

        if (socket && socket.readyState !== WebSocket.CLOSED && socket.readyState !== WebSocket.CLOSING) {
            socket.close(code);
        }
    }

    private handleOpen(): void {
        this.clearTimer('connect');
        this.connected = true;
        this.lastReceiveTime = Date.now();
        this.send(
            makeControl(ControlType.ClientHello, (writer) => {
                writer.writeUInt16(networkProtocolVersion);
                writer.writeUInt16(this.settings.protocolVersion);
            }),
        );
        this.events.onConnected();
    }

    private handleMessage(data: unknown): void {
        if (!(data instanceof ArrayBuffer)) {
            this.events.onError('received a text message');
            return;
        }

        this.lastReceiveTime = Date.now();

        try {
            this.splitter.push(new Uint8Array(data), (id, body) => {
                // 앞 패킷을 처리하다 연결을 닫았으면 남은 패킷은 버림
                if (this.connected) {
                    this.dispatch(id, body);
                }
            });
        } catch (error) {
            this.events.onError(error instanceof Error ? error.message : String(error));
        }
    }

    private dispatch(id: number, body: Uint8Array): void {
        if (id === controlPacketId) {
            this.handleControl(new PacketReader(body));
        } else {
            this.events.onPacket(id, body);
        }
    }

    private handleControl(reader: PacketReader): void {
        const type = reader.readUInt16() as ControlType;

        switch (type) {
            case ControlType.ServerHello: {
                const interval = reader.readUInt16();
                const timeout = reader.readUInt16();
                endControl(reader);
                this.startHeartbeat(interval * 1000, timeout * 1000);
                return;
            }
            case ControlType.Ping:
                endControl(reader);
                this.send(makeControl(ControlType.Pong));
                return;
            case ControlType.Pong:
                endControl(reader);
                return;
            case ControlType.Disconnect:
                this.reason = reader.readUInt16() as DisconnectReason;
                endControl(reader);
                console.info(
                    `[realtime-net] server is closing the connection: ${DisconnectReason[this.reason] ?? this.reason}`,
                );
                return;
        }

        const handler = this.controlHandlers.get(type);

        if (!handler) {
            throw new PacketError(`unknown control type ${type}`);
        }

        handler(reader);
    }

    private startHeartbeat(interval: number, timeout: number): void {
        this.clearTimer('heartbeat');

        if (interval <= 0) {
            return;
        }

        const ping = makeControl(ControlType.Ping);
        this.heartbeatTimer = setInterval(() => {
            if (timeout > 0 && Date.now() - this.lastReceiveTime >= timeout) {
                this.events.onError('heartbeat timed out');
                return;
            }

            this.send(ping);
        }, interval);
    }

    private detach(): void {
        this.clearTimer('connect');
        this.clearTimer('heartbeat');
        this.connected = false;

        if (this.socket) {
            this.socket.onopen = null;
            this.socket.onmessage = null;
            this.socket.onclose = null;
            this.socket = null;
        }
    }

    private clearTimer(which: 'connect' | 'heartbeat'): void {
        if (which === 'connect' && this.connectTimer !== null) {
            clearTimeout(this.connectTimer);
            this.connectTimer = null;
        } else if (which === 'heartbeat' && this.heartbeatTimer !== null) {
            clearInterval(this.heartbeatTimer);
            this.heartbeatTimer = null;
        }
    }
}
