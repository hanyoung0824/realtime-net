// 서버 세션의 재접속 토큰. C++ ClientSession에 해당
// 로그인하면 서버가 토큰을 주고(SessionStarted), 다시 접속하면 그 토큰으로 세션을 이어 감(Resume)

import { ControlType, endControl, makeControl, sessionTokenLength } from './control.js';
import { PacketError } from './packet.js';
import type { ServerConnection } from './server-connection.js';

export class ClientSession {
    private token = '';

    constructor(
        private readonly connection: ServerConnection,
        onResumed: () => void,
        onLost: () => void,
    ) {
        connection.registerControl(ControlType.SessionStarted, (reader) => {
            const token = reader.readString();
            endControl(reader);

            if (token.length !== sessionTokenLength) {
                throw new PacketError('invalid session token');
            }

            this.token = token;
        });
        connection.registerControl(ControlType.SessionResumed, (reader) => {
            endControl(reader);
            console.info('[realtime-net] session resumed');
            onResumed();
        });
        connection.registerControl(ControlType.ResumeFailed, (reader) => {
            endControl(reader);
            console.info('[realtime-net] session resume failed, login again');
            this.token = '';
            onLost();
        });
    }

    // 서버에 세션이 있음 (로그인함)
    get exists(): boolean {
        return this.token !== '';
    }

    // 다시 접속한 직후. 세션이 있으면 이어 달라고 보냄
    resume(): void {
        if (this.token) {
            this.connection.send(makeControl(ControlType.Resume, (writer) => writer.writeString(this.token)));
        }
    }

    // 스스로 나갈 때. 세션이 있으면 재접속 대기 없이 바로 끝내 달라고 보냄
    logout(): void {
        if (this.token) {
            this.connection.send(makeControl(ControlType.Logout));
        }
    }

    clear(): void {
        this.token = '';
    }
}
