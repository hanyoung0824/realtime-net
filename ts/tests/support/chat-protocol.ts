// 테스트용 채팅 서버(tests/app)의 패킷. C++ 정의는 tests/app/protocol에 있음. 바꾸면 같이 바꿈
import { definePacket, firstAppPacketId } from '../../src/packet.js';

export const chatProtocolVersion = 1;

export enum NicknameResult {
    Ok = 0,
    Empty = 1,
    Duplicate = 2,
    AlreadySet = 3,
}

export const Chat = definePacket<{ message: string }>('Chat', firstAppPacketId, {
    read: (reader) => ({ message: reader.readString() }),
    write: (writer, value) => writer.writeString(value.message),
});

export const ChatNotify = definePacket<{ sender: string; message: string }>('ChatNotify', firstAppPacketId + 1, {
    read: (reader) => ({ sender: reader.readString(), message: reader.readString() }),
    write: (writer, value) => {
        writer.writeString(value.sender);
        writer.writeString(value.message);
    },
});

export const SetNickname = definePacket<{ nickname: string }>('SetNickname', firstAppPacketId + 2, {
    read: (reader) => ({ nickname: reader.readString() }),
    write: (writer, value) => writer.writeString(value.nickname),
});

export const SetNicknameResult = definePacket<{ result: NicknameResult; nickname: string }>(
    'SetNicknameResult',
    firstAppPacketId + 3,
    {
        read: (reader) => ({ result: reader.readUInt16() as NicknameResult, nickname: reader.readString() }),
        write: (writer, value) => {
            writer.writeUInt16(value.result);
            writer.writeString(value.nickname);
        },
    },
);
