// 통합 테스트용: 테스트 채팅 서버 프로세스와, 그 앞에서 연결을 끊어 네트워크 단절을 흉내 내는 TCP 프록시
import { spawn, type ChildProcess } from 'node:child_process';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { connect, createServer, type AddressInfo, type Server, type Socket } from 'node:net';
import { tmpdir } from 'node:os';
import path from 'node:path';

// 빌드한 테스트 채팅 서버(test_app_server). 없으면 통합 테스트를 건너뜀
export const serverPath = process.env.REALTIME_NET_TEST_SERVER;

export async function waitFor(predicate: () => boolean, timeoutMs: number, message: string): Promise<void> {
    const deadline = Date.now() + timeoutMs;

    while (!predicate()) {
        if (Date.now() >= deadline) {
            throw new Error(message);
        }

        await new Promise((resolve) => setTimeout(resolve, 20));
    }
}

export function sleep(ms: number): Promise<void> {
    return new Promise((resolve) => setTimeout(resolve, ms));
}

async function listen(server: Server): Promise<number> {
    await new Promise<void>((resolve, reject) => {
        server.once('error', reject);
        server.listen(0, '127.0.0.1', resolve);
    });
    return (server.address() as AddressInfo).port;
}

async function freePort(): Promise<number> {
    const probe = createServer();
    const port = await listen(probe);
    await new Promise((resolve) => probe.close(resolve));
    return port;
}

type Config = { [key: string]: unknown };

function merge(base: Config, overrides: Config): Config {
    const result: Config = { ...base };

    for (const [key, value] of Object.entries(overrides)) {
        const current = result[key];
        const bothObjects =
            typeof value === 'object' && value !== null && typeof current === 'object' && current !== null;
        result[key] = bothObjects ? merge(current as Config, value as Config) : value;
    }

    return result;
}

export class TestServer {
    output = '';

    private constructor(
        readonly port: number,
        private readonly process: ChildProcess,
        private readonly directory: string,
    ) {
        process.stdout?.on('data', (chunk: Buffer) => (this.output += chunk.toString()));
        process.stderr?.on('data', (chunk: Buffer) => (this.output += chunk.toString()));
    }

    // WebSocket으로 띄움. overrides는 설정 파일에 덮어씀 (예: { network: { maxConnections: 1 } })
    static async start(overrides: Config = {}): Promise<TestServer> {
        const port = await freePort();
        const directory = mkdtempSync(path.join(tmpdir(), 'realtime-net-ts-'));
        const configPath = path.join(directory, 'server-config.json');
        writeFileSync(configPath, JSON.stringify(merge({ network: { transport: 'websocket', port } }, overrides)));

        const server = new TestServer(
            port,
            spawn(serverPath!, [configPath], { stdio: ['ignore', 'pipe', 'pipe'] }),
            directory,
        );
        await waitFor(() => server.output.includes('listening') || server.exited, 5000, 'server did not start');

        if (server.exited) {
            throw new Error(`server exited at startup:\n${server.output}`);
        }

        return server;
    }

    get url(): string {
        return `ws://127.0.0.1:${this.port}`;
    }

    get exited(): boolean {
        return this.process.exitCode !== null || this.process.signalCode !== null;
    }

    // 정상 종료(SIGINT). Windows는 신호를 보낼 수 없어 쓰지 않음
    async shutdown(): Promise<void> {
        await this.kill('SIGINT');
    }

    async stop(): Promise<void> {
        await this.kill('SIGKILL');
        rmSync(this.directory, { recursive: true, force: true });
    }

    private async kill(signal: NodeJS.Signals): Promise<void> {
        if (this.exited) {
            return;
        }

        const exited = new Promise((resolve) => this.process.once('exit', resolve));
        this.process.kill(signal);
        await exited;
    }
}

// 클라이언트와 서버 사이에서 바이트를 그대로 넘김
export class TcpProxy {
    // 켜면 새 접속을 받자마자 끊음. 서버에 닿지 못하는 동안을 흉내 냄
    refusing = false;
    private readonly sockets = new Set<Socket>();
    private server!: Server;
    port = 0;

    static async start(targetPort: number): Promise<TcpProxy> {
        const proxy = new TcpProxy();
        proxy.server = createServer((client) => proxy.accept(client, targetPort));
        proxy.port = await listen(proxy.server);
        return proxy;
    }

    get url(): string {
        return `ws://127.0.0.1:${this.port}`;
    }

    // 지금 연결을 모두 끊음. 새 접속은 계속 받음
    dropAll(): void {
        for (const socket of this.sockets) {
            socket.destroy();
        }

        this.sockets.clear();
    }

    async close(): Promise<void> {
        this.dropAll();
        await new Promise((resolve) => this.server.close(resolve));
    }

    private accept(client: Socket, targetPort: number): void {
        if (this.refusing) {
            client.destroy();
            return;
        }

        const upstream = connect(targetPort, '127.0.0.1');

        for (const [socket, other] of [
            [client, upstream],
            [upstream, client],
        ]) {
            this.sockets.add(socket);
            socket.pipe(other);
            socket.on('error', () => other.destroy());
            socket.on('close', () => {
                this.sockets.delete(socket);
                other.destroy();
            });
        }
    }
}
