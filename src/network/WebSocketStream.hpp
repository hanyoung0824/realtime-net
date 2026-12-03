#pragma once

#include <boost/asio.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/websocket.hpp>

#include <chrono>
#include <string>
#include <utility>

namespace realtimenet
{
    // 평문 WebSocket(ws://). TcpStream과 같은 형태
    // 패킷 형식은 TCP와 같고, 보낼 패킷 묶음을 바이너리 메시지 하나에 담음. 받는 쪽은 메시지 경계를 보지 않고 바이트를
    // 이어 붙여 TCP처럼 패킷 헤더로 나누므로 메시지 하나에 패킷이 여러 개 있거나 패킷이 메시지에 걸쳐도 됨
    // 핸드셰이크 뒤 시간 제한은 엔진의 하트비트와 closeTimeout이 맡으므로 Beast의 시간 제한과 keep-alive ping은 쓰지
    // 않음
    struct WebSocketStream
    {
        using Socket = boost::beast::websocket::stream<boost::beast::tcp_stream>;

        static constexpr const char *name = "WebSocket";

        static boost::asio::ip::tcp::socket &lowestLayer(Socket &socket)
        {
            return boost::beast::get_lowest_layer(socket).socket();
        }

        // 핸드셰이크를 마치고 연결로 쓰기 전에 한 번 부름
        static void configure(Socket &socket)
        {
            boost::system::error_code ec;
            lowestLayer(socket).set_option(boost::asio::ip::tcp::no_delay(true), ec);
            socket.binary(true);
        }

        // 업그레이드 요청을 받아 응답함. timeout 안에 끝나지 않으면 실패. 요청 경로는 보지 않음
        template <typename Handler>
        static void asyncAccept(Socket &socket, std::chrono::seconds timeout, Handler &&handler)
        {
            boost::beast::get_lowest_layer(socket).expires_after(timeout);
            socket.set_option(
                boost::beast::websocket::stream_base::decorator([](boost::beast::websocket::response_type &response) {
                    response.set(boost::beast::http::field::server, "realtime-net");
                }));
            socket.async_accept(
                [&socket, handler = std::forward<Handler>(handler)](const boost::system::error_code &ec) mutable {
                    boost::beast::get_lowest_layer(socket).expires_never();
                    handler(ec);
                });
        }

        // 접속한 소켓으로 업그레이드를 요청함. 경로는 "/". 시간 제한은 부르는 쪽이 소켓을 닫아 걺
        template <typename Handler>
        static void asyncHandshake(Socket &socket, const std::string &host, unsigned short port, Handler &&handler)
        {
            socket.set_option(
                boost::beast::websocket::stream_base::decorator([](boost::beast::websocket::request_type &request) {
                    request.set(boost::beast::http::field::user_agent, "realtime-net");
                }));
            socket.async_handshake(host + ':' + std::to_string(port), "/", std::forward<Handler>(handler));
        }

        // 메시지 경계와 상관없이 받은 만큼 채움. Ping과 Close 프레임은 Beast가 여기서 처리함
        template <typename Buffers, typename Handler>
        static void asyncReadSome(Socket &socket, const Buffers &buffers, Handler &&handler)
        {
            socket.async_read_some(buffers, std::forward<Handler>(handler));
        }

        // 버퍼 목록 전체를 바이너리 메시지 하나로 보냄
        template <typename Buffers, typename Handler>
        static void asyncWrite(Socket &socket, const Buffers &buffers, Handler &&handler)
        {
            socket.async_write(buffers, std::forward<Handler>(handler));
        }

        // Close 프레임을 보내고 상대의 Close 프레임을 기다림. 그동안 받은 데이터는 버리며, 끝나면 소켓을 닫고 진행 중인
        // 읽기가 closed로 끝남
        template <typename Handler> static void asyncCloseSend(Socket &socket, Handler &&handler)
        {
            socket.async_close(boost::beast::websocket::close_code::normal, std::forward<Handler>(handler));
        }

        // 읽기 오류가 상대의 정상 종료인지. Close 프레임 없이 TCP가 끊긴 경우(eof)도 상대가 나간 것으로 봄
        static bool isClosedByPeer(const boost::system::error_code &ec)
        {
            return ec == boost::beast::websocket::error::closed || ec == boost::asio::error::eof;
        }
    };
} // namespace realtimenet
