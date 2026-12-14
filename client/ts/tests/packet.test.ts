import { describe, expect, it } from 'vitest';

import {
    definePacket,
    maxPacketSize,
    PacketError,
    PacketSplitter,
    readBody,
    serialize,
    type PacketType,
} from '../src/packet.js';

// 시험용 패킷: 문자열 하나와 uint16 플래그(0 또는 1)
const Text = definePacket<{ text: string; flag: boolean }>('Text', 1, {
    read: (reader) => {
        const text = reader.readString();
        const flag = reader.readUInt16();

        if (flag > 1) {
            throw new PacketError('flag must be 0 or 1');
        }

        return { text, flag: flag === 1 };
    },
    write: (writer, value) => {
        writer.writeString(value.text);
        writer.writeUInt16(value.flag ? 1 : 0);
    },
});

const Big = definePacket<{ value: bigint }>('Big', 2, {
    read: (reader) => ({ value: reader.readUInt64() }),
    write: (writer, packet) => writer.writeUInt64(packet.value),
});

function roundTrip<T>(type: PacketType<T>, value: T): T {
    const bytes = serialize(type, value);
    const size = bytes[0] | (bytes[1] << 8);
    const id = bytes[2] | (bytes[3] << 8);
    expect(size).toBe(bytes.length);
    expect(id).toBe(type.id);
    return readBody(type, bytes.subarray(4));
}

describe('packet format', () => {
    it('matches the C++ byte layout', () => {
        // size 12, id 1, 문자열 길이 4 + "abcd", uint16 0 (C++ PacketWriter와 같은 little-endian)
        expect(Array.from(serialize(Text, { text: 'abcd', flag: false }))).toEqual([
            12, 0, 1, 0, 4, 0, 97, 98, 99, 100, 0, 0,
        ]);
        expect(readBody(Text, new Uint8Array([1, 0, 97, 1, 0]))).toEqual({ text: 'a', flag: true });
        expect(() => readBody(Text, new Uint8Array([1, 0, 97, 2, 0]))).toThrow(PacketError);
    });

    it('writes uint64 little-endian', () => {
        expect(Array.from(serialize(Big, { value: 1n }).subarray(4))).toEqual([1, 0, 0, 0, 0, 0, 0, 0]);
        expect(roundTrip(Big, { value: 0x0102_0304_0506_0708n })).toEqual({ value: 0x0102_0304_0506_0708n });
        expect(roundTrip(Big, { value: 0xffff_ffff_ffff_ffffn })).toEqual({ value: 0xffff_ffff_ffff_ffffn });
    });

    it('writes int32 and float32 little-endian and reads them back', () => {
        const Numbers = definePacket<{ i: number; f: number }>('Numbers', 100, {
            read: (reader) => ({ i: reader.readInt32(), f: reader.readFloat32() }),
            write: (writer, value) => {
                writer.writeInt32(value.i);
                writer.writeFloat32(value.f);
            },
        });

        const bytes = serialize(Numbers, { i: -2, f: 1.5 });
        // -2 = 0xfffffffe, 1.5 = 0x3fc00000
        expect(Array.from(bytes.subarray(4))).toEqual([0xfe, 0xff, 0xff, 0xff, 0x00, 0x00, 0xc0, 0x3f]);

        expect(roundTrip(Numbers, { i: -0x8000_0000, f: -12.25 })).toEqual({ i: -0x8000_0000, f: -12.25 });
        expect(roundTrip(Numbers, { i: 0x7fff_ffff, f: 0 })).toEqual({ i: 0x7fff_ffff, f: 0 });
        // float32로 반올림됨
        expect(roundTrip(Numbers, { i: 0, f: 0.1 }).f).toBe(Math.fround(0.1));

        expect(() => serialize(Numbers, { i: 0x8000_0000, f: 0 })).toThrow(RangeError);
        expect(() => serialize(Numbers, { i: 1.5, f: 0 })).toThrow(RangeError);
        expect(() => serialize(Numbers, { i: 0, f: Number.NaN })).toThrow(RangeError);
        expect(() => serialize(Numbers, { i: 0, f: Number.POSITIVE_INFINITY })).toThrow(RangeError);
        expect(() => readBody(Numbers, new Uint8Array([0, 0, 0, 0, 0, 0, 0]))).toThrow(PacketError);
    });

    it('rejects short, long and invalid bodies', () => {
        expect(() => readBody(Text, new Uint8Array([5, 0, 97]))).toThrow(PacketError);
        expect(() => readBody(Text, new Uint8Array([1, 0, 97, 0]))).toThrow(PacketError);
        expect(() => readBody(Text, new Uint8Array([1, 0, 97, 0, 0, 0]))).toThrow(PacketError);
        // 잘린 UTF-8
        expect(() => readBody(Text, new Uint8Array([2, 0, 0xea, 0xb0]))).toThrow(PacketError);
    });

    it('refuses packets larger than the maximum', () => {
        expect(() => serialize(Text, { text: 'x'.repeat(maxPacketSize), flag: false })).toThrow(RangeError);
    });

    it('refuses packet id 0, which is for control packets', () => {
        expect(() => definePacket<{ a: number }>('Bad', 0, { read: () => ({ a: 0 }), write: () => {} })).toThrow(RangeError);
    });

    it('splits a byte stream into packets wherever the chunks break', () => {
        const a = serialize(Text, { text: 'first', flag: false });
        const b = serialize(Text, { text: '두 번째', flag: true });
        const stream = new Uint8Array([...a, ...b]);

        for (let cut = 0; cut <= stream.length; ++cut) {
            const splitter = new PacketSplitter();
            const texts: string[] = [];
            const collect = (id: number, body: Uint8Array) => {
                expect(id).toBe(Text.id);
                texts.push(readBody(Text, body).text);
            };
            splitter.push(stream.subarray(0, cut), collect);
            splitter.push(stream.subarray(cut), collect);
            expect(texts).toEqual(['first', '두 번째']);
        }
    });

    it('rejects an impossible packet size', () => {
        expect(() => new PacketSplitter().push(new Uint8Array([3, 0, 1, 0]), () => {})).toThrow(PacketError);
        expect(() => new PacketSplitter().push(new Uint8Array([0x01, 0x10, 1, 0]), () => {})).toThrow(PacketError);
    });
});
