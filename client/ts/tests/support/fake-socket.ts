// 단위 테스트용 가짜 WebSocket. Connection이 쓰는 부분(readyState, send, close, onopen, onmessage, onclose)만 흉내 냄
// 서버 쪽 동작은 accept(), receive(), drop()으로 테스트가 직접 일으킴

import { ControlType, makeControl } from '../../src/control.js';
import { controlPacketId, PacketReader } from '../../src/packet.js';

export class FakeSocket {
    static readonly CONNECTING = 0;
    static readonly OPEN = 1;
    static readonly CLOSING = 2;
    static readonly CLOSED = 3;

    // 만든 순서대로. 테스트마다 비움
    static instances: FakeSocket[] = [];

    static get last(): FakeSocket {
        const socket = FakeSocket.instances.at(-1);

        if (!socket) {
            throw new Error('no socket was created');
        }

        return socket;
    }

    readyState = FakeSocket.CONNECTING;
    binaryType = 'blob';
    onopen: (() => void) | null = null;
    onmessage: ((event: { data: unknown }) => void) | null = null;
    onclose: (() => void) | null = null;
    readonly sent: Uint8Array[] = [];
    // 클라이언트가 close()로 넘긴 코드. 부르지 않았으면 없음
    closeCode?: number;

    constructor(readonly url: string) {
        FakeSocket.instances.push(this);
    }

    send(bytes: Uint8Array): void {
        this.sent.push(new Uint8Array(bytes));
    }

    close(code?: number): void {
        this.closeCode = code ?? 1005;
        this.readyState = FakeSocket.CLOSED;
    }

    // 서버가 연결을 받음
    accept(): void {
        this.readyState = FakeSocket.OPEN;
        this.onopen?.();
    }

    // 서버가 보낸 패킷. 여러 개를 메시지 하나로 붙여 보냄
    receive(...packets: Uint8Array[]): void {
        const size = packets.reduce((total, packet) => total + packet.length, 0);
        const message = new Uint8Array(size);
        let offset = 0;

        for (const packet of packets) {
            message.set(packet, offset);
            offset += packet.length;
        }

        this.onmessage?.({ data: message.buffer });
    }

    // 서버가 끊었거나 네트워크가 끊김. 접속하기 전이면 접속 실패
    drop(): void {
        this.readyState = FakeSocket.CLOSED;
        this.onclose?.();
    }

    // 클라이언트가 보낸 제어 패킷의 종류
    get controls(): ControlType[] {
        return this.sentControls.map((control) => control.type);
    }

    // 클라이언트가 보낸 제어 패킷. reader는 종류 다음부터 읽음
    get sentControls(): { type: ControlType; reader: PacketReader }[] {
        return this.sent
            .filter((bytes) => (bytes[2] | (bytes[3] << 8)) === controlPacketId)
            .map((bytes) => {
                const reader = new PacketReader(bytes.subarray(4));
                return { type: reader.readUInt16() as ControlType, reader };
            });
    }
}

// 서버가 보내는 제어 패킷
export const server = {
    hello: (intervalSeconds: number, timeoutSeconds: number) =>
        makeControl(ControlType.ServerHello, (writer) => {
            writer.writeUInt16(intervalSeconds);
            writer.writeUInt16(timeoutSeconds);
        }),
    ping: () => makeControl(ControlType.Ping),
    pong: () => makeControl(ControlType.Pong),
    sessionStarted: (token: string) => makeControl(ControlType.SessionStarted, (writer) => writer.writeString(token)),
    sessionResumed: () => makeControl(ControlType.SessionResumed),
    resumeFailed: () => makeControl(ControlType.ResumeFailed),
    disconnect: (reason: number) => makeControl(ControlType.Disconnect, (writer) => writer.writeUInt16(reason)),
};
