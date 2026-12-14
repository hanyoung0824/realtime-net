// Client 단위 테스트. 가짜 WebSocket과 가짜 타이머로 서버 없이 돌림
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';

import { Client, type DisconnectInfo } from '../src/client.js';
import type { ClientSettings } from '../src/client-settings.js';
import { ControlType, DisconnectReason, networkProtocolVersion, sessionTokenLength } from '../src/control.js';
import { definePacket, serialize } from '../src/packet.js';
import { FakeSocket, server } from './support/fake-socket.js';

const appVersion = 7;
const token = 'a'.repeat(sessionTokenLength);

const Note = definePacket<{ text: string }>('Note', 1, {
    read: (reader) => ({ text: reader.readString() }),
    write: (writer, value) => writer.writeString(value.text),
});

// 이벤트를 순서대로 모음
function record(connection: Client): { events: string[]; disconnects: DisconnectInfo[] } {
    const events: string[] = [];
    const disconnects: DisconnectInfo[] = [];
    connection.onConnected = () => events.push('connected');
    connection.onDisconnected = (info) => {
        events.push('disconnected');
        disconnects.push(info);
    };
    connection.onSessionResumed = () => events.push('resumed');
    connection.onSessionLost = () => events.push('lost');
    return { events, disconnects };
}

async function connected(options: Partial<ClientSettings> = {}) {
    const connection = new Client({ url: 'ws://test', protocolVersion: appVersion, ...options });
    const log = record(connection);
    const connecting = connection.connect();
    const socket = FakeSocket.last;
    socket.accept();
    await connecting;
    return { connection, socket, ...log };
}

beforeEach(() => {
    FakeSocket.instances = [];
    vi.useFakeTimers();
    vi.stubGlobal('WebSocket', FakeSocket);
    vi.spyOn(console, 'info').mockImplementation(() => {});
    vi.spyOn(console, 'error').mockImplementation(() => {});
});

afterEach(() => {
    vi.useRealTimers();
    vi.unstubAllGlobals();
    vi.restoreAllMocks();
});

describe('handshake', () => {
    it('sends ClientHello first with the network and app versions', async () => {
        const { socket } = await connected();

        expect(socket.url).toBe('ws://test');
        expect(socket.binaryType).toBe('arraybuffer');
        const [hello] = socket.sentControls;
        expect(hello.type).toBe(ControlType.ClientHello);
        expect(hello.reader.readUInt16()).toBe(networkProtocolVersion);
        expect(hello.reader.readUInt16()).toBe(appVersion);
        expect(hello.reader.isEnd()).toBe(true);
        expect(socket.sent).toHaveLength(1);
    });

    it('refuses an app version that is not a uint16', () => {
        expect(() => new Client({ url: 'ws://test', protocolVersion: 0x10000 })).toThrow(RangeError);
    });
});

describe('heartbeat', () => {
    it('sends Ping at the interval from ServerHello', async () => {
        const { socket } = await connected();
        socket.receive(server.hello(1, 10));

        vi.advanceTimersByTime(3000);
        expect(socket.controls.filter((type) => type === ControlType.Ping)).toHaveLength(3);
    });

    it('answers the server Ping with Pong', async () => {
        const { socket } = await connected();
        socket.receive(server.ping());

        expect(socket.controls.at(-1)).toBe(ControlType.Pong);
    });

    it('drops the connection when nothing arrives for the timeout, and reconnects', async () => {
        const { socket, disconnects } = await connected();
        socket.receive(server.hello(1, 3));

        vi.advanceTimersByTime(2999);
        expect(disconnects).toEqual([]);
        expect(socket.controls.filter((type) => type === ControlType.Ping)).toHaveLength(2);

        vi.advanceTimersByTime(1);
        expect(disconnects).toEqual([{ reason: undefined, willReconnect: true }]);
        expect(socket.readyState).toBe(FakeSocket.CLOSED);
    });

    it('counts any received packet as alive', async () => {
        const { socket, disconnects } = await connected();
        socket.receive(server.hello(1, 3));

        vi.advanceTimersByTime(2500);
        socket.receive(server.pong());
        vi.advanceTimersByTime(2500);
        expect(disconnects).toEqual([]);

        vi.advanceTimersByTime(1000);
        expect(disconnects).toHaveLength(1);
    });
});

describe('reconnect', () => {
    it('waits 1, 2, 4 seconds between attempts up to reconnectMaxDelaySeconds, and starts over after connecting', async () => {
        const { socket } = await connected({ reconnectMaxDelaySeconds: 3 });
        socket.drop();

        // 다음 시도까지 기다리는 시간. 시도한 접속은 받지 않고 실패시킴
        for (const delay of [1000, 2000, 3000, 3000]) {
            const count = FakeSocket.instances.length;
            vi.advanceTimersByTime(delay - 1);
            expect(FakeSocket.instances).toHaveLength(count);
            vi.advanceTimersByTime(1);
            expect(FakeSocket.instances).toHaveLength(count + 1);
            FakeSocket.last.drop();
        }

        // 접속에 성공하면 다시 1초부터
        vi.advanceTimersByTime(3000);
        FakeSocket.last.accept();
        FakeSocket.last.drop();
        const count = FakeSocket.instances.length;
        vi.advanceTimersByTime(1000);
        expect(FakeSocket.instances).toHaveLength(count + 1);
    });

    it('does not reconnect when reconnectMaxDelaySeconds is 0', async () => {
        const { connection, socket, disconnects } = await connected({ reconnectMaxDelaySeconds: 0 });
        socket.drop();

        expect(disconnects).toEqual([{ reason: undefined, willReconnect: false }]);
        vi.advanceTimersByTime(60_000);
        expect(FakeSocket.instances).toHaveLength(1);
        expect(connection.canConnect).toBe(true);
    });

    it('resumes the session with the token after reconnecting', async () => {
        const { connection, socket, events } = await connected();
        socket.receive(server.sessionStarted(token));
        expect(connection.hasSession).toBe(true);

        socket.drop();
        vi.advanceTimersByTime(1000);
        const next = FakeSocket.last;
        next.accept();

        const [hello, resume] = next.sentControls;
        expect(hello.type).toBe(ControlType.ClientHello);
        expect(resume.type).toBe(ControlType.Resume);
        expect(resume.reader.readString()).toBe(token);

        next.receive(server.sessionResumed());
        expect(events).toEqual(['connected', 'disconnected', 'connected', 'resumed']);
        expect(connection.hasSession).toBe(true);
    });

    it('forgets the session when the server cannot resume it', async () => {
        const { connection, socket, events } = await connected();
        socket.receive(server.sessionStarted(token));
        socket.drop();
        vi.advanceTimersByTime(1000);
        FakeSocket.last.accept();
        FakeSocket.last.receive(server.resumeFailed());

        expect(events.at(-1)).toBe('lost');
        expect(connection.hasSession).toBe(false);

        // 다음 재접속에는 Resume을 보내지 않음
        FakeSocket.last.drop();
        vi.advanceTimersByTime(1000);
        FakeSocket.last.accept();
        expect(FakeSocket.last.controls).toEqual([ControlType.ClientHello]);
    });

    it('drops the connection on a session token of the wrong length', async () => {
        const { socket, disconnects } = await connected();
        socket.receive(server.sessionStarted('short'));

        expect(disconnects).toEqual([{ reason: undefined, willReconnect: true }]);
    });
});

describe('disconnect reasons', () => {
    it.each([
        [DisconnectReason.ServerShutdown, true],
        [DisconnectReason.ServerFull, true],
        [DisconnectReason.Kicked, false],
        [DisconnectReason.LoginTimeout, false],
        [DisconnectReason.VersionMismatch, false],
        [DisconnectReason.Replaced, false],
    ])('reason %i reconnects: %s', async (reason, willReconnect) => {
        const { connection, socket, disconnects } = await connected();
        socket.receive(server.sessionStarted(token));
        socket.receive(server.disconnect(reason));
        socket.drop();

        expect(disconnects).toEqual([{ reason, willReconnect }]);
        // 다시 접속해도 같은 결과인 이유면 세션도 버림
        expect(connection.hasSession).toBe(willReconnect);
        vi.advanceTimersByTime(60_000);
        expect(FakeSocket.instances.length > 1).toBe(willReconnect);
        expect(connection.canConnect).toBe(!willReconnect);
    });
});

describe('quit', () => {
    it('sends Logout when there is a session, closes and does not reconnect', async () => {
        const { connection, socket, disconnects } = await connected();
        socket.receive(server.sessionStarted(token));
        connection.quit();

        expect(socket.controls.at(-1)).toBe(ControlType.Logout);
        expect(socket.closeCode).toBe(1000);
        expect(disconnects).toEqual([{ reason: undefined, willReconnect: false }]);
        expect(connection.hasSession).toBe(false);

        connection.quit();
        vi.advanceTimersByTime(60_000);
        expect(disconnects).toHaveLength(1);
        expect(FakeSocket.instances).toHaveLength(1);
        expect(connection.canConnect).toBe(true);
    });

    it('does not send Logout without a session', async () => {
        const { connection, socket } = await connected();
        connection.quit();

        expect(socket.controls).toEqual([ControlType.ClientHello]);
    });

    it('stops waiting to reconnect', async () => {
        const { connection, socket } = await connected();
        socket.drop();
        connection.quit();

        vi.advanceTimersByTime(60_000);
        expect(FakeSocket.instances).toHaveLength(1);
    });
});

describe('connect', () => {
    it('refuses to connect again while connected or waiting to reconnect', async () => {
        const { connection, socket } = await connected();
        await expect(connection.connect()).rejects.toThrow('already connected');

        socket.drop();
        await expect(connection.connect()).rejects.toThrow('already connected');
    });

    it('fails the first connect without retrying', async () => {
        const connection = new Client({ url: 'ws://test', protocolVersion: appVersion });
        const connecting = connection.connect();
        FakeSocket.last.drop();

        await expect(connecting).rejects.toThrow('could not connect');
        vi.advanceTimersByTime(60_000);
        expect(FakeSocket.instances).toHaveLength(1);
        expect(connection.canConnect).toBe(true);
    });

    it('fails the first connect after connectTimeoutSeconds', async () => {
        const connection = new Client({ url: 'ws://test', protocolVersion: appVersion, connectTimeoutSeconds: 2 });
        const connecting = connection.connect();
        const failed = expect(connecting).rejects.toThrow('connect timed out');

        vi.advanceTimersByTime(2000);
        await failed;
        expect(FakeSocket.last.readyState).toBe(FakeSocket.CLOSED);
    });

    it('fails the first connect when closed before connecting', async () => {
        const connection = new Client({ url: 'ws://test', protocolVersion: appVersion });
        const connecting = connection.connect();
        connection.quit();

        await expect(connecting).rejects.toThrow('closed before connecting');
    });
});

describe('events and packets', () => {
    it('pairs onConnected with onDisconnected and stays quiet for failed attempts', async () => {
        const { socket, events } = await connected();
        socket.drop();

        vi.advanceTimersByTime(1000);
        FakeSocket.last.drop(); // 실패한 시도
        vi.advanceTimersByTime(2000);
        FakeSocket.last.accept();
        FakeSocket.last.drop();
        vi.advanceTimersByTime(1000);
        FakeSocket.last.accept();

        expect(events).toEqual(['connected', 'disconnected', 'connected', 'disconnected', 'connected']);
    });

    it('drops packets sent while disconnected', async () => {
        const { connection, socket } = await connected();
        connection.send(Note, { text: 'before' });
        socket.drop();
        connection.send(Note, { text: 'lost' });

        vi.advanceTimersByTime(1000);
        FakeSocket.last.accept();
        connection.send(Note, { text: 'after' });

        expect(socket.sent).toHaveLength(2); // ClientHello, before
        expect(FakeSocket.last.sent).toHaveLength(2); // ClientHello, after
    });

    it('hands received packets to their handler and drops the connection on an unknown id', async () => {
        const { connection, socket, disconnects } = await connected();
        const notes: string[] = [];
        connection.registerHandler(Note, (note) => notes.push(note.text));
        expect(() => connection.registerHandler(Note, () => {})).toThrow('already registered');

        const Other = definePacket<{ text: string }>('Other', 2, Note);
        socket.receive(serialize(Note, { text: 'one' }), serialize(Note, { text: 'two' }));
        expect(notes).toEqual(['one', 'two']);

        socket.receive(serialize(Other, { text: 'unknown' }));
        expect(disconnects).toEqual([{ reason: undefined, willReconnect: true }]);
    });
});
