// 실제 서버에 붙는 통합 테스트. 빌드한 테스트 채팅 서버(tests/app/server)를 WebSocket으로 띄움
// REALTIME_NET_TEST_SERVER가 없으면 건너뜀. 예 (Windows, 저장소 폴더에서 빌드한 뒤):
//   cd client/ts && REALTIME_NET_TEST_SERVER=../../build/windows/tests/app/server/Debug/server.exe npm test
import { afterEach, describe, expect, it } from 'vitest';

import { Client, type DisconnectInfo } from '../src/client.js';
import type { ClientSettings } from '../src/client-settings.js';
import { DisconnectReason } from '../src/control.js';
import {
    Chat,
    ChatNotify,
    chatProtocolVersion,
    NicknameResult,
    SetNickname,
    SetNicknameResult,
} from './support/chat-protocol.js';
import { serverPath, sleep, TcpProxy, TestServer, waitFor } from './support/test-server.js';

class ChatClient {
    readonly connection: Client;
    readonly notices: { sender: string; message: string }[] = [];
    readonly results: { result: NicknameResult; nickname: string }[] = [];
    readonly events: string[] = [];
    readonly disconnects: DisconnectInfo[] = [];

    constructor(url: string, options: Partial<ClientSettings> = {}) {
        this.connection = new Client({
            url,
            protocolVersion: chatProtocolVersion,
            reconnectMaxDelaySeconds: 0,
            ...options,
        });
        this.connection.registerHandler(ChatNotify, (packet) => this.notices.push(packet));
        this.connection.registerHandler(SetNicknameResult, (packet) => this.results.push(packet));
        this.connection.onConnected = () => this.events.push('connected');
        this.connection.onDisconnected = (info) => {
            this.events.push('disconnected');
            this.disconnects.push(info);
        };
        this.connection.onSessionResumed = () => this.events.push('resumed');
        this.connection.onSessionLost = () => this.events.push('lost');
        clients.push(this);
    }

    // 닉네임을 정하면 서버가 세션을 시작함
    async login(nickname: string): Promise<void> {
        const count = this.results.length;
        this.connection.send(SetNickname, { nickname });
        await waitFor(() => this.results.length > count, 3000, `${nickname}: no SetNicknameResult`);
        expect(this.results.at(-1)).toEqual({ result: NicknameResult.Ok, nickname });
        expect(this.connection.hasSession).toBe(true);
    }

    async waitForNotice(message: string): Promise<{ sender: string; message: string }> {
        await waitFor(() => this.notices.some((notice) => notice.message === message), 3000, `no notice "${message}"`);
        return this.notices.find((notice) => notice.message === message)!;
    }

    async waitForDisconnect(timeoutMs = 3000): Promise<DisconnectInfo> {
        await waitFor(() => this.disconnects.length > 0, timeoutMs, 'not disconnected');
        return this.disconnects[0];
    }
}

let clients: ChatClient[] = [];
let servers: TestServer[] = [];
let proxies: TcpProxy[] = [];

async function startServer(overrides = {}): Promise<TestServer> {
    const server = await TestServer.start(overrides);
    servers.push(server);
    return server;
}

async function startProxy(server: TestServer): Promise<TcpProxy> {
    const proxy = await TcpProxy.start(server.port);
    proxies.push(proxy);
    return proxy;
}

afterEach(async () => {
    clients.forEach((client) => client.connection.quit());
    await Promise.all(proxies.map((proxy) => proxy.close()));
    await Promise.all(servers.map((server) => server.stop()));
    clients = [];
    servers = [];
    proxies = [];
});

describe.skipIf(!serverPath)('test chat server', { timeout: 20_000 }, () => {
    it('chats with another client in the same packet format as the C++ server', async () => {
        const server = await startServer();
        const alice = new ChatClient(server.url);
        const bob = new ChatClient(server.url);
        await alice.connection.connect();
        await bob.connection.connect();
        await alice.login('alice');
        await bob.login('bob');

        alice.connection.send(Chat, { message: 'hello, 안녕' });
        expect(await bob.waitForNotice('hello, 안녕')).toEqual({ sender: 'alice', message: 'hello, 안녕' });
        expect(await alice.waitForNotice('bob joined')).toEqual({ sender: 'Server', message: 'bob joined' });

        // 서버의 결과 패킷도 읽음
        const carol = new ChatClient(server.url);
        await carol.connection.connect();
        carol.connection.send(SetNickname, { nickname: 'alice' });
        await waitFor(() => carol.results.length > 0, 3000, 'no SetNicknameResult');
        expect(carol.results[0]).toEqual({ result: NicknameResult.Duplicate, nickname: '' });
    });

    it('is disconnected for a different app protocol version and does not reconnect', async () => {
        const server = await startServer();
        const client = new ChatClient(server.url, {
            protocolVersion: chatProtocolVersion + 1,
            reconnectMaxDelaySeconds: 1,
        });
        await client.connection.connect();

        expect(await client.waitForDisconnect()).toEqual({
            reason: DisconnectReason.VersionMismatch,
            willReconnect: false,
        });
        expect(client.connection.canConnect).toBe(true);
    });

    it('stays connected through the heartbeat', async () => {
        const server = await startServer({ network: { heartbeat: { intervalSeconds: 1, timeoutSeconds: 3 } } });
        const client = new ChatClient(server.url);
        await client.connection.connect();
        await client.login('alice');

        await sleep(4500);
        expect(client.disconnects).toEqual([]);
        expect(client.connection.isConnected).toBe(true);
        expect(server.output).not.toContain('Heartbeat timeout');
    });

    it('is disconnected when it does not log in within loginTimeoutSeconds', async () => {
        const server = await startServer({ network: { loginTimeoutSeconds: 1 } });
        const client = new ChatClient(server.url, { reconnectMaxDelaySeconds: 1 });
        await client.connection.connect();

        expect(await client.waitForDisconnect()).toEqual({
            reason: DisconnectReason.LoginTimeout,
            willReconnect: false,
        });
    });

    it('is told the server is full and keeps trying', async () => {
        const server = await startServer({ network: { maxConnections: 1 } });
        const first = new ChatClient(server.url);
        await first.connection.connect();
        await first.login('alice');

        const second = new ChatClient(server.url, { reconnectMaxDelaySeconds: 1 });
        await second.connection.connect();
        expect(await second.waitForDisconnect()).toEqual({ reason: DisconnectReason.ServerFull, willReconnect: true });
    });

    it('resumes the session after the network drops', async () => {
        const server = await startServer();
        const proxy = await startProxy(server);
        const client = new ChatClient(proxy.url, { reconnectMaxDelaySeconds: 5 });
        await client.connection.connect();
        await client.login('alice');

        proxy.dropAll();
        await waitFor(() => client.events.includes('resumed'), 5000, 'session was not resumed');
        expect(client.events).toEqual(['connected', 'disconnected', 'connected', 'resumed']);
        expect(client.disconnects).toEqual([{ reason: undefined, willReconnect: true }]);
        await waitFor(() => server.output.includes('alice reconnected'), 2000, 'server did not resume the session');

        // 이어진 세션으로 그대로 채팅함
        client.connection.send(Chat, { message: 'still here' });
        await client.waitForNotice('still here');
    });

    it('logs in again when the session ended while it was away', async () => {
        const server = await startServer({ network: { session: { resumeTimeoutSeconds: 1 } } });
        const proxy = await startProxy(server);
        const client = new ChatClient(proxy.url, { reconnectMaxDelaySeconds: 5 });
        await client.connection.connect();
        await client.login('alice');

        // 1초 뒤 첫 재시도는 막고, 2초 더 뒤의 재시도가 닿을 때는 세션이 이미 끝남
        proxy.refusing = true;
        proxy.dropAll();
        await sleep(2000);
        proxy.refusing = false;

        await waitFor(() => client.events.includes('lost'), 5000, 'session loss was not reported');
        expect(client.events).not.toContain('resumed');
        expect(client.connection.hasSession).toBe(false);
        await client.login('alice');
    });

    it('ends the session at once on quit() with Logout', async () => {
        const server = await startServer();
        const alice = new ChatClient(server.url);
        const bob = new ChatClient(server.url);
        await alice.connection.connect();
        await bob.connection.connect();
        await alice.login('alice');
        await bob.login('bob');

        // Logout이 없으면 재접속을 30초(기본값) 기다린 뒤에야 나감
        alice.connection.quit();
        await bob.waitForNotice('alice left');
    });

    // Windows는 신호로 정상 종료시킬 수 없음
    it.skipIf(process.platform === 'win32')('is told the server is shutting down and tries to reconnect', async () => {
        const server = await startServer();
        const client = new ChatClient(server.url, { reconnectMaxDelaySeconds: 1 });
        await client.connection.connect();
        await client.login('alice');

        await server.shutdown();
        expect(await client.waitForDisconnect()).toEqual({
            reason: DisconnectReason.ServerShutdown,
            willReconnect: true,
        });
    });
});
