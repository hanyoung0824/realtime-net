"""채팅 서버 시나리오 테스트. CTest가 시나리오마다 따로 부름.

사용법: server_tests.py --server <server 실행 파일> --base-config <server-config.jsonc> [--transport tcp|websocket]
    [--client <client 실행 파일> --client-config <client-config.jsonc>] <시나리오>

시나리오마다 기본 설정에 바꿀 값만 덮어 임시 설정 파일을 만들고, 빈 포트로 서버를 띄움.
끝나면 서버를 정상 종료시키고(SIGINT, Windows는 강제 종료) 종료 코드를 확인함.
실패하면 종료 코드 1과 함께 이유와 서버 출력을 남김.
"""
import argparse
import base64
import copy
import json
import os
import select
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

# 통신 형식을 그대로 베낀 값. 테스트는 프로토콜을 직접 다루므로 C++ 헤더를 쓰지 않음
# 앱 tests/app/protocol/Protocol.hpp, 엔진 network/internal/realtimenet/network/PacketHeader.hpp와 network/include/realtimenet/network/DisconnectReason.hpp가 바뀌면 함께 고침
CHAT, CHAT_NOTIFY, SET_NICKNAME, SET_NICKNAME_RESULT = 1, 2, 3, 4
CONTROL_PACKET_ID, PING, CLIENT_HELLO, DISCONNECT, LOGOUT = 0, 2, 8, 9, 10
ENGINE_PROTOCOL_VERSION, APP_PROTOCOL_VERSION = 1, 1
# 엔진 DisconnectReason
REASON_SERVER_SHUTDOWN, REASON_KICKED, REASON_LOGIN_TIMEOUT = 1, 2, 3
REASON_VERSION_MISMATCH, REASON_SERVER_FULL = 4, 6


class TestFailure(Exception):
    pass


def check(condition, message):
    if not condition:
        raise TestFailure(message)


def wait_until(predicate, timeout, message):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if predicate():
            return
        time.sleep(0.02)
    raise TestFailure(message)


def string_field(text):
    body = text.encode()
    return struct.pack("<H", len(body)) + body


def client_hello(engine_version=ENGINE_PROTOCOL_VERSION, app_version=APP_PROTOCOL_VERSION):
    return packet(CONTROL_PACKET_ID, struct.pack("<HHH", CLIENT_HELLO, engine_version, app_version))


def packet(packet_id, body=b""):
    return struct.pack("<HH", 4 + len(body), packet_id) + body


# 서버와 클라이언트가 쓸 전송 방식. main()이 --transport로 정함
TRANSPORT = "tcp"

WS_BINARY, WS_CLOSE, WS_PING, WS_PONG = 0x2, 0x8, 0x9, 0xA


class WebSocket:
    """시나리오가 쓰는 소켓 함수(sendall, recv, shutdown, close, setsockopt)를 WebSocket 위에 흉내 냄.
    보낸 데이터는 바이너리 메시지 하나로 보내고, 받은 메시지는 경계 없이 이어 붙여 돌려줌. 엔진도 같은 방식으로 다룸.
    서버의 Close 프레임은 TCP의 FIN처럼 recv()가 b""로 알리고, 답하는 Close 프레임은 close()나 shutdown()이 보냄.
    그래서 close_on_eof=False인 클라이언트는 TCP 때처럼 서버의 닫기에 답하지 않고 버팀"""

    def __init__(self, port, headers=None):
        self.sock = socket.create_connection(("127.0.0.1", port))
        self.lock = threading.Lock()
        self.raw = b""
        self.payload = b""
        self.closed = False
        self.close_sent = False
        key = base64.b64encode(os.urandom(16)).decode()
        # 앞단 프록시가 붙이는 머리글(X-Real-IP 등)을 흉내 낼 때 씀
        extra = "".join(f"{name}: {value}\r\n" for name, value in (headers or {}).items())
        self.sock.sendall((f"GET / HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nUpgrade: websocket\r\n"
                           f"Connection: Upgrade\r\nSec-WebSocket-Key: {key}\r\n"
                           f"Sec-WebSocket-Version: 13\r\n{extra}\r\n").encode())
        while b"\r\n\r\n" not in self.raw:
            data = self.sock.recv(4096)
            if not data:
                raise OSError("connection closed during WebSocket handshake")
            self.raw += data
        response, self.raw = self.raw.split(b"\r\n\r\n", 1)
        if not response.startswith(b"HTTP/1.1 101"):
            raise OSError("WebSocket handshake refused: " + response.split(b"\r\n")[0].decode())

    def setsockopt(self, *args):
        self.sock.setsockopt(*args)

    def sendall(self, data):
        self._send_frame(WS_BINARY, data)

    def recv(self, size):
        while not self.payload and not self.closed:
            if not self._read_frame():
                data = self.sock.recv(65536)
                if not data:
                    self.closed = True
                self.raw += data
        data, self.payload = self.payload[:size], self.payload[size:]
        return data

    def shutdown(self, how):
        self._send_close()
        self.sock.shutdown(how)

    def close(self):
        self._send_close()
        self.sock.close()

    def _send_close(self):
        if self.close_sent:
            return
        self.close_sent = True
        try:
            self._send_frame(WS_CLOSE, struct.pack(">H", 1000))
        except OSError:
            pass

    def _send_frame(self, opcode, data):
        # 클라이언트가 보내는 프레임은 반드시 마스킹함
        header = bytes([0x80 | opcode])
        if len(data) < 126:
            header += bytes([0x80 | len(data)])
        elif len(data) < 65536:
            header += bytes([0x80 | 126]) + struct.pack(">H", len(data))
        else:
            header += bytes([0x80 | 127]) + struct.pack(">Q", len(data))
        mask = os.urandom(4)
        masked = bytes(byte ^ mask[i % 4] for i, byte in enumerate(data))
        with self.lock:
            self.sock.sendall(header + mask + masked)

    def _read_frame(self):
        """버퍼에 프레임이 다 있으면 하나 처리하고 True"""
        if len(self.raw) < 2:
            return False
        opcode, length, offset = self.raw[0] & 0x0F, self.raw[1] & 0x7F, 2
        if length == 126:
            if len(self.raw) < 4:
                return False
            length, offset = struct.unpack_from(">H", self.raw, 2)[0], 4
        elif length == 127:
            if len(self.raw) < 10:
                return False
            length, offset = struct.unpack_from(">Q", self.raw, 2)[0], 10
        if len(self.raw) < offset + length:
            return False
        data, self.raw = self.raw[offset:offset + length], self.raw[offset + length:]
        if opcode == WS_PING:
            self._send_frame(WS_PONG, data)
        elif opcode == WS_CLOSE:
            self.closed = True
        elif opcode in (0x0, 0x1, WS_BINARY):
            self.payload += data
        return True


def connect(port, headers=None):
    """TRANSPORT에 맞는 소켓으로 서버에 접속함. headers는 WebSocket 업그레이드 요청에 붙임"""
    if TRANSPORT == "websocket":
        return WebSocket(port, headers)
    return socket.create_connection(("127.0.0.1", port))


class Client:
    """채팅 프로토콜만 아는 테스트용 클라이언트. Ping은 보내지 않음."""

    def __init__(self, port, name=None, hello=True, close_on_eof=True, headers=None):
        self.sock = connect(port, headers)
        self.notifies = []
        self.logged_in = False
        self.closed_reason = None
        self.disconnect_reason = None
        self.pings = 0
        # 실제 클라이언트처럼 서버가 끊으면 소켓을 닫음. False면 닫지 않고 버팀
        self.close_on_eof = close_on_eof
        # 서버가 바로 끊는 경우 읽기 스레드가 소켓을 먼저 닫을 수 있어 hello는 읽기 전에 보냄
        if hello:
            try:
                self.send(client_hello())
            except OSError:
                pass
        threading.Thread(target=self._read, daemon=True).start()
        if name:
            self.send(packet(SET_NICKNAME, string_field(name)))
            wait_until(lambda: self.logged_in, 3, f"{name} did not log in")

    def send(self, data):
        self.sock.sendall(data)

    def chat(self, text):
        self.send(packet(CHAT, string_field(text)))

    def messages_from(self, sender):
        return [message for who, message in self.notifies if who == sender]

    def close(self):
        # 읽기 스레드가 recv에서 기다리는 소켓은 close()만으로는 연결이 끊기지 않을 수 있어 먼저 shutdown함
        try:
            self.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self.sock.close()

    def _read(self):
        buffer = b""
        try:
            while True:
                data = self.sock.recv(65536)
                if not data:
                    self.closed_reason = "closed"
                    if self.close_on_eof:
                        self.sock.close()
                    return
                buffer += data
                while len(buffer) >= 4:
                    size, packet_id = struct.unpack_from("<HH", buffer)
                    if len(buffer) < size:
                        break
                    body, buffer = buffer[4:size], buffer[size:]
                    self._handle(packet_id, body)
        except OSError as error:
            self.closed_reason = type(error).__name__

    def _handle(self, packet_id, body):
        if packet_id == CONTROL_PACKET_ID:
            control_type = struct.unpack_from("<H", body)[0]
            if control_type == DISCONNECT:
                self.disconnect_reason = struct.unpack_from("<H", body, 2)[0]
            elif control_type == PING:
                self.pings += 1
        elif packet_id == SET_NICKNAME_RESULT:
            self.logged_in = struct.unpack_from("<H", body)[0] == 0
        elif packet_id == CHAT_NOTIFY:
            length = struct.unpack_from("<H", body)[0]
            sender = body[2:2 + length].decode()
            message_length = struct.unpack_from("<H", body, 2 + length)[0]
            message = body[4 + length:4 + length + message_length].decode()
            self.notifies.append((sender, message))


class TcpProxy:
    """클라이언트와 서버 사이에서 바이트를 그대로 넘김. drop_all()로 연결을 끊어 네트워크 단절을 흉내 냄.
    stall을 True로 하면 이후 접속은 받기만 하고 서버로 넘기지 않아, 접속한 뒤 응답이 없는 서버를 흉내 냄."""

    def __init__(self, server_port):
        self.server_port = server_port
        self.stall = False
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        self.sockets = []
        self.lock = threading.Lock()
        threading.Thread(target=self._accept, daemon=True).start()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.drop_all()
        self.listener.close()

    def drop_all(self):
        with self.lock:
            sockets, self.sockets = self.sockets, []
        for sock in sockets:
            try:
                sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            sock.close()

    def _accept(self):
        while True:
            try:
                downstream, _ = self.listener.accept()
                if self.stall:
                    with self.lock:
                        self.sockets.append(downstream)
                    continue
                upstream = socket.create_connection(("127.0.0.1", self.server_port))
            except OSError:
                return
            with self.lock:
                self.sockets += [downstream, upstream]
            threading.Thread(target=self._pump, args=(downstream, upstream), daemon=True).start()
            threading.Thread(target=self._pump, args=(upstream, downstream), daemon=True).start()

    @staticmethod
    def _pump(source, target):
        try:
            while data := source.recv(65536):
                target.sendall(data)
        except OSError:
            pass
        for sock in (source, target):
            try:
                sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass


class AppClientProcess:
    """client 실행 파일을 띄워 표준 입력으로 조작하고 표준 출력을 모음."""

    def __init__(self, context, port, overrides=None):
        with open(context.client_config, encoding="utf-8") as file:
            config = merge(load_jsonc(file), {"network": {"transport": TRANSPORT, "port": port,
                                                        "reconnectMaxDelaySeconds": 1}})
        config = merge(config, overrides or {})
        self.config_path = os.path.join(context.directory, "client-config.json")
        with open(self.config_path, "w", encoding="utf-8") as file:
            json.dump(config, file)
        self.process = subprocess.Popen([context.client, self.config_path], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.output = ""
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.process.stdout:
            self.output += line

    def type(self, line):
        self.process.stdin.write(line + "\n")
        self.process.stdin.flush()

    def wait_for(self, text, timeout=3):
        wait_until(lambda: text in self.output, timeout, f"client did not print '{text}':\n{self.output}")

    def wait_exit(self, timeout=10):
        return self.process.wait(timeout=timeout)

    def kill(self):
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait()


# 시나리오: (설정에 덮어쓸 값, 실행 함수)

def chat(port, context):
    alice = Client(port, "alice")
    bob = Client(port, "bob")
    wait_until(lambda: ("Server", "bob joined") in alice.notifies, 2, "alice did not see bob join")

    alice.chat("hello from alice")
    bob.chat("hi alice")
    for client in (alice, bob):
        wait_until(lambda: client.messages_from("alice") == ["hello from alice"]
                   and client.messages_from("bob") == ["hi alice"], 2, "chat was not broadcast to everyone")


def receive_limit(port, context):
    observer = Client(port, "observer")
    flooder = Client(port)
    ping = packet(CONTROL_PACKET_ID, struct.pack("<H", PING))
    try:
        flooder.send(ping * 300)
    except OSError:
        pass
    wait_until(lambda: flooder.closed_reason is not None, 2, "flooder was not disconnected")
    time.sleep(0.2)
    check(observer.closed_reason is None, "observer was disconnected too")


def heartbeat(port, context):
    silent = Client(port, "silent")
    start = time.time()
    wait_until(lambda: silent.closed_reason is not None, 6, "silent client was not disconnected")
    elapsed = time.time() - start
    check(2.0 <= elapsed <= 5.0, f"disconnected after {elapsed:.1f}s, expected about 3s")
    # 서버도 intervalSeconds(1초)마다 Ping을 보냄. 답하지 않는 클라이언트는 그래도 끊김
    check(silent.pings >= 1, "server did not send Ping")


def send_queue_limit(port, context):
    sleeper_socket = connect(port)
    sleeper_socket.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
    sleeper_socket.sendall(client_hello() + packet(SET_NICKNAME, string_field("sleeper")))
    spammer = Client(port, "spammer")

    message = packet(CHAT, string_field("x" * 1000)) * 50
    deadline = time.time() + 10
    reset = False
    while time.time() < deadline and not reset:
        spammer.send(message)
        time.sleep(0.01)
        reset = "Send queue over" in context.server_output()
    check(reset, "server did not reset the client that stopped reading")
    check(spammer.closed_reason is None, "spammer was disconnected too")
    sleeper_socket.close()


def shutdown(port, context):
    # 재접속을 기다리는 세션 둘과 연결된 사용자 하나가 남은 상태에서 정상 종료
    for name in ("first", "second"):
        Client(port, name).close()
    wait_until(lambda: context.server_output().count("waiting for reconnect") == 2, 2, "sessions were not detached")
    online = Client(port, "online")
    guest = Client(port)

    if not context.can_signal():
        return
    elapsed, code = context.stop_server()
    check(code == 0, f"server exited with {code}")
    check(elapsed <= 2, f"server took {elapsed:.1f}s to shut down")
    for client in (online, guest):
        check(client.disconnect_reason == REASON_SERVER_SHUTDOWN,
              f"client was not told about the shutdown (reason {client.disconnect_reason})")


def force_shutdown(port, context):
    # 상대가 끊어 주지 않아 정상 종료가 closeTimeout(5초)까지 걸리는 상황에서 두 번째 신호로 바로 끝냄
    if not context.can_signal():
        return
    stubborn = Client(port, "stubborn", close_on_eof=False)
    context.server.process.send_signal(signal.SIGINT)
    wait_until(lambda: stubborn.disconnect_reason == REASON_SERVER_SHUTDOWN, 2, "first signal did not start shutdown")
    check(context.server.process.poll() is None, "server stopped before the peer closed")
    start = time.time()
    elapsed, code = context.stop_server()
    check(code == 0, f"server exited with {code}")
    check(time.time() - start <= 1.5, "second signal did not stop the server at once")


def login_timeout(port, context):
    idle = Client(port)
    start = time.time()
    wait_until(lambda: idle.closed_reason is not None, 4, "idle connection was not closed")
    check(idle.disconnect_reason == REASON_LOGIN_TIMEOUT, f"unexpected reason {idle.disconnect_reason}")
    elapsed = time.time() - start
    check(0.5 <= elapsed <= 3, f"closed after {elapsed:.1f}s, expected about 1s")
    logged_in = Client(port, "member")
    time.sleep(1.5)
    check(logged_in.closed_reason is None, "logged-in client was closed by the login timeout")


def max_connections(port, context):
    first = Client(port, "first")
    second = Client(port, "second")
    third = Client(port)
    wait_until(lambda: third.closed_reason is not None, 2, "connection over the limit was accepted")
    check(third.disconnect_reason == REASON_SERVER_FULL, f"unexpected reason {third.disconnect_reason}")
    check(first.closed_reason is None and second.closed_reason is None, "existing clients were closed")
    wait_until(lambda: "refused" in context.server_output(), 2, "refusal was not logged")


def real_ip(port, context):
    # 테스트 클라이언트는 127.0.0.1(사설 주소)에서 접속하므로 앞단 프록시로 보고 X-Real-IP를 믿음
    forwarded = {"X-Real-IP": "203.0.113.5"}
    first = Client(port, "first", headers=forwarded)
    wait_until(lambda: "203.0.113.5 (via 127.0.0.1:" in context.server_output(), 2,
               "forwarded address was not used")

    # 같은 주소의 두 번째 연결은 maxConnectionsPerAddress(1)를 넘음
    second = Client(port, headers=forwarded)
    wait_until(lambda: second.closed_reason is not None, 2, "second connection from one address was accepted")
    check(second.disconnect_reason == REASON_SERVER_FULL, f"unexpected reason {second.disconnect_reason}")
    wait_until(lambda: "Too many connections from 203.0.113.5" in context.server_output(), 2,
               "per-address refusal was not logged")

    # 다른 주소는 받음. 머리글이 없거나 IP가 아니면 소켓 주소(사설)를 쓰므로 세지 않음
    Client(port, "other", headers={"X-Real-IP": "203.0.113.6"})
    Client(port, "local1")
    Client(port, "local2")
    Client(port, "bogus", headers={"X-Real-IP": "not-an-ip"})
    check(first.closed_reason is None, "first client was closed")

    # 연결이 닫히면 그 주소의 자리가 빔
    first.close()
    time.sleep(0.3)
    Client(port, "again", headers=forwarded)


def pending_handshakes(port, context):
    # 업그레이드 요청을 보내지 않는 소켓이 maxPendingHandshakes(1)를 채움
    idle = socket.create_connection(("127.0.0.1", port))
    time.sleep(0.2)
    try:
        WebSocket(port)
        raise TestFailure("handshake over the limit was accepted")
    except OSError:
        pass
    wait_until(lambda: "Too many pending handshakes" in context.server_output(), 2, "drop was not logged")

    # 붙잡던 소켓이 닫히면 다시 받음
    idle.close()
    time.sleep(0.2)
    Client(port, "member")


def task_exception(port, context):
    # 타이머와 post() 작업이 던진 예외는 로그만 남기고 서버는 계속 돎
    alice = Client(port, "alice")
    alice.chat("!throw-post")
    wait_until(lambda: "Exception in posted task: test posted exception" in context.server_output(), 2,
               "posted task exception was not logged")
    alice.chat("!throw-timer")
    wait_until(lambda: "Exception in timer task: test timer exception" in context.server_output(), 2,
               "timer task exception was not logged")

    # 예외를 던진 타이머가 멈추지 않고 다시 돎. 같은 로그는 1초에 한 번만 남으므로 그 뒤에 다시 던짐
    time.sleep(1.2)
    alice.chat("!throw-timer")
    wait_until(lambda: context.server_output().count("Exception in timer task: test timer exception") >= 2, 2,
               "timer stopped after an exception")

    # 서버가 계속 패킷을 처리함
    bob = Client(port, "bob")
    alice.chat("still alive")
    wait_until(lambda: bob.messages_from("alice") == ["still alive"], 2, "server stopped handling packets")
    check(alice.closed_reason is None, "alice was disconnected")


def version_mismatch(port, context):
    old = Client(port, hello=False)
    old.send(client_hello(app_version=APP_PROTOCOL_VERSION + 1))
    wait_until(lambda: old.closed_reason is not None, 2, "client with another version was not closed")
    check(old.disconnect_reason == REASON_VERSION_MISMATCH, f"unexpected reason {old.disconnect_reason}")

    # ClientHello 없이 보낸 응용 패킷은 받지 않음
    rude = Client(port, hello=False)
    rude.send(packet(SET_NICKNAME, string_field("rude")))
    wait_until(lambda: rude.closed_reason is not None, 2, "packet before ClientHello was accepted")


def logout(port, context):
    observer = Client(port, "observer")
    leaver = Client(port, "leaver")
    leaver.send(packet(CONTROL_PACKET_ID, struct.pack("<H", LOGOUT)))
    # 재접속 대기(30초) 없이 바로 나감
    wait_until(lambda: ("Server", "leaver left") in observer.notifies, 1, "logout did not end the session at once")


def reconnect(port, context):
    # 실제 클라이언트를 프록시 너머로 붙이고, 프록시가 연결을 끊었을 때 세션을 이어 가는지 확인
    check(context.client is not None, "--client is required")
    observer = Client(port, "observer")
    with TcpProxy(port) as proxy:
        app_client = AppClientProcess(context, proxy.port)
        try:
            app_client.type("alice")
            app_client.wait_for("Entered the chat as alice")

            proxy.drop_all()
            app_client.wait_for("reconnecting")
            app_client.wait_for("Reconnected", timeout=5)
            wait_until(lambda: "alice reconnected" in context.server_output(), 2, "server did not resume the session")

            app_client.type("back again")
            wait_until(lambda: observer.messages_from("alice") == ["back again"], 2, "chat after reconnect was lost")

            # 빈 줄로 나가면 Logout을 보내 재접속 대기 없이 바로 "left"가 나감
            app_client.type("")
            wait_until(lambda: ("Server", "alice left") in observer.notifies, 2, "quitting did not log out")
            check(app_client.wait_exit() == 0, "client exited with an error")
        finally:
            app_client.kill()


def fill_accept_queue(address):
    """accept하지 않는 소켓의 대기열을 채워 다음 접속이 끝나지 않게 함. 반환한 소켓들이 열려 있는 동안 유지됨"""
    sockets = []
    for _ in range(16):
        sock = socket.socket()
        sock.setblocking(False)
        sock.connect_ex(address)
        sockets.append(sock)
        _, connected, _ = select.select([], [sock], [], 0.3)
        if not connected:
            return sockets
    raise TestFailure("accept queue did not fill up")


def quit_while_connecting(port, context):
    # 재접속 시도가 끝나지 않는 동안 나가면 connectTimeout(5초)을 기다리지 않고 끝나는지 확인
    # 대기열이 찼을 때 Windows는 접속을 바로 거절해 이 상황을 만들 수 없음
    if os.name == "nt":
        return
    check(context.client is not None, "--client is required")
    with socket.create_server(("127.0.0.1", 0), backlog=0) as listener:
        listener.settimeout(5)
        app_client = AppClientProcess(context, listener.getsockname()[1])
        waiting = []
        try:
            connection, _ = listener.accept()
            app_client.wait_for("Enter your nickname")
            waiting = fill_accept_queue(listener.getsockname())
            connection.close()
            app_client.wait_for("reconnecting")

            # 1초 뒤 시작한 재접속 시도가 진행 중일 때 나감
            time.sleep(2)
            check("Failed to connect" not in app_client.output, "reconnect attempt ended too early")
            start = time.time()
            app_client.type("")
            check(app_client.wait_exit() == 0, "client exited with an error")
            elapsed = time.time() - start
            check(elapsed <= 2, f"client took {elapsed:.1f}s to quit")
            # 시도하는 중에 나간 것이 맞는지도 확인
            app_client.wait_for(": canceled")
        finally:
            app_client.kill()
            for sock in waiting:
                sock.close()


def quit_while_handshaking(port, context):
    # 재접속이 TCP 연결 뒤 WebSocket 핸드셰이크에서 멈춘 동안 나가면 connectTimeout(5초)을 기다리지 않고 끝나는지 확인
    check(context.client is not None, "--client is required")
    with TcpProxy(port) as proxy:
        app_client = AppClientProcess(context, proxy.port)
        try:
            app_client.wait_for("Enter your nickname")
            proxy.stall = True
            proxy.drop_all()
            app_client.wait_for("reconnecting")

            # 1초 뒤 시작한 재접속이 업그레이드 응답을 기다리는 동안 나감
            time.sleep(2)
            check("Failed to connect" not in app_client.output, "reconnect attempt ended too early")
            start = time.time()
            app_client.type("")
            check(app_client.wait_exit() == 0, "client exited with an error")
            elapsed = time.time() - start
            check(elapsed <= 2, f"client took {elapsed:.1f}s to quit")
            app_client.wait_for(": canceled")
        finally:
            app_client.kill()


def accept_and_disconnect(listener, reason=None):
    """클라이언트의 접속을 받고, reason이 있으면 알린 뒤 끊음"""
    connection, _ = listener.accept()
    with connection:
        connection.settimeout(5)
        # ClientHello를 읽지 않고 닫으면 RST가 나가 클라이언트가 Disconnect를 못 받을 수 있음
        check(connection.recv(4096) == client_hello(), "client did not send ClientHello first")
        if reason is not None:
            connection.sendall(packet(CONTROL_PACKET_ID, struct.pack("<HH", DISCONNECT, reason)))
        connection.shutdown(socket.SHUT_WR)
        check(connection.recv(4096) == b"", "client sent unexpected data")


def client_disconnect_reason(port, context):
    # 서버가 알린 이유가 실제 클라이언트의 응용까지 가고, 이유에 따라 재접속 여부가 정해지는지 확인
    check(context.client is not None, "--client is required")
    # 네트워크 로그에도 이유가 나오고 안내 문장 중간에 끼어들 수 있어 끔
    quiet = {"log": {"network": {"console": {"level": "error"}}, "app": {"console": {"level": "error"}}}}
    with socket.create_server(("127.0.0.1", 0)) as listener:
        listener.settimeout(5)
        app_client = AppClientProcess(context, listener.getsockname()[1], quiet)
        try:
            accept_and_disconnect(listener, REASON_SERVER_SHUTDOWN)
            app_client.wait_for("Disconnected from server (server shutdown), reconnecting...")

            # 이전 연결의 이유가 남아 있지 않아야 함
            accept_and_disconnect(listener)
            app_client.wait_for("Disconnected from server, reconnecting...")

            accept_and_disconnect(listener, REASON_KICKED)
            app_client.wait_for("Disconnected from server (kicked), press Enter to exit")

            # 재접속한다면 1초 뒤에 접속함
            reconnected, _, _ = select.select([listener], [], [], 2)
            check(not reconnected, "client reconnected after being kicked")

            app_client.type("")
            check(app_client.wait_exit() == 0, "client exited with an error")
        finally:
            app_client.kill()


HIGH_RECEIVE_LIMIT = {"network": {"receiveLimit": {"packetsPerSecond": 100000}}}

SCENARIOS = {
    "chat": ({}, chat),
    "receive_limit": ({}, receive_limit),
    "heartbeat": ({"network": {"heartbeat": {"intervalSeconds": 1, "timeoutSeconds": 3}}}, heartbeat),
    "send_queue_limit": (HIGH_RECEIVE_LIMIT, send_queue_limit),
    "shutdown": ({}, shutdown),
    "force_shutdown": ({}, force_shutdown),
    "login_timeout": ({"network": {"loginTimeoutSeconds": 1}}, login_timeout),
    "max_connections": ({"network": {"maxConnections": 2}}, max_connections),
    # WebSocket 전용
    "real_ip": ({"network": {"realIpHeader": "X-Real-IP", "maxConnectionsPerAddress": 1}}, real_ip),
    "pending_handshakes": ({"network": {"maxPendingHandshakes": 1}}, pending_handshakes),
    "task_exception": ({}, task_exception),
    "version_mismatch": ({}, version_mismatch),
    "logout": ({}, logout),
    "reconnect": ({}, reconnect),
    "quit_while_connecting": ({}, quit_while_connecting),
    "quit_while_handshaking": ({}, quit_while_handshaking),
    "client_disconnect_reason": ({}, client_disconnect_reason),
}


def load_jsonc(file):
    """// 와 /* */ 주석이 있는 JSON(JSONC)을 읽음. 문자열 안의 // 는 주석으로 보지 않음"""
    text = file.read()
    result = []
    i = 0
    while i < len(text):
        if text[i] == '"':
            end = i + 1
            while text[end] != '"':
                end += 2 if text[end] == "\\" else 1
            result.append(text[i:end + 1])
            i = end + 1
        elif text.startswith("//", i):
            end = text.find("\n", i)
            i = len(text) if end < 0 else end
        elif text.startswith("/*", i):
            i = text.index("*/", i) + 2
        else:
            result.append(text[i])
            i += 1
    return json.loads("".join(result))


def merge(base, overrides):
    result = copy.deepcopy(base)
    for key, value in overrides.items():
        if isinstance(value, dict) and isinstance(result.get(key), dict):
            result[key] = merge(result[key], value)
        else:
            result[key] = value
    return result


def free_port():
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


class ServerProcess:
    def __init__(self, server, config):
        self.output_file = tempfile.TemporaryFile(mode="w+")
        flags = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0
        self.process = subprocess.Popen([server, config], stdout=self.output_file, stderr=subprocess.STDOUT,
                                        creationflags=flags)

    def output(self):
        self.output_file.flush()
        self.output_file.seek(0)
        return self.output_file.read()

    def stop(self):
        """정상 종료시키고 걸린 시간과 종료 코드를 반환. 이미 끝났으면 그 종료 코드를 반환
        Windows는 신호를 보낼 수 없어 강제 종료하고 (None, None)을 반환함"""
        if self.process.poll() is not None:
            return 0.0, self.process.returncode
        start = time.time()
        if os.name == "nt":
            self.process.kill()
            self.process.wait()
            return None, None
        self.process.send_signal(signal.SIGINT)
        try:
            code = self.process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
            return time.time() - start, None
        return time.time() - start, code


class Context:
    def __init__(self, server, args, directory):
        self.server = server
        self.client = args.client
        self.client_config = args.client_config
        self.directory = directory

    def server_output(self):
        return self.server.output()

    @staticmethod
    def can_signal():
        """정상 종료 신호를 보낼 수 있는지. Windows에서는 신호로 확인하는 부분을 건너뜀"""
        return os.name != "nt"

    def stop_server(self):
        return self.server.stop()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", required=True)
    parser.add_argument("--base-config", required=True)
    parser.add_argument("--client")
    parser.add_argument("--client-config")
    parser.add_argument("--transport", choices=["tcp", "websocket"], default="tcp")
    parser.add_argument("scenario", choices=sorted(SCENARIOS))
    args = parser.parse_args()
    global TRANSPORT
    TRANSPORT = args.transport

    overrides, run = SCENARIOS[args.scenario]
    with open(args.base_config, encoding="utf-8") as file:
        config = merge(load_jsonc(file), overrides)
    port = free_port()
    config = merge(config, {"network": {"port": port, "transport": TRANSPORT}})

    with tempfile.TemporaryDirectory() as directory:
        config_path = os.path.join(directory, "server-config.json")
        with open(config_path, "w", encoding="utf-8") as file:
            json.dump(config, file)

        server = ServerProcess(args.server, config_path)
        context = Context(server, args, directory)
        failure = None
        try:
            wait_until(lambda: "listening" in server.output() or server.process.poll() is not None, 5,
                       "server did not start")
            check(server.process.poll() is None, "server exited at startup")
            run(port, context)
        except (TestFailure, OSError, subprocess.TimeoutExpired) as error:
            failure = str(error)

        # 시나리오가 서버를 이미 멈췄으면 그 결과를 그대로 씀
        _, code = server.stop()
        if failure is None and code is not None and code != 0:
            failure = f"server exited with {code}"

        if failure:
            print(f"FAIL {args.scenario} ({TRANSPORT}): {failure}")
            print("----- server output -----")
            print(server.output())
            return 1
        print(f"PASS {args.scenario} ({TRANSPORT})")
        return 0


if __name__ == "__main__":
    sys.exit(main())
