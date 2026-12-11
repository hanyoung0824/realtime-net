#pragma once

#include <boost/asio.hpp>

#include <chrono>
#include <string>
#include <utility>

namespace realtimenet
{
    // 연결 객체와 전송 계층이 프로토콜별 소켓을 다루는 방법. 같은 형태로 WebSocketStream이 있음
    // StreamConnection, ConnectionRegistry, StreamServerTransport, StreamClientTransport의 템플릿 인자로 씀
    // TCP는 소켓으로 바이트를 그대로 주고받으며 핸드셰이크가 없음
    struct TcpStream
    {
        using Socket = boost::asio::ip::tcp::socket;

        static constexpr const char *name = "TCP";

        static boost::asio::ip::tcp::socket &lowestLayer(Socket &socket)
        {
            return socket;
        }

        // 핸드셰이크를 마치고 연결로 쓰기 전에 한 번 부름
        static void configure(Socket &socket)
        {
            // 작은 패킷을 ACK가 올 때까지 붙잡아 두는 Nagle 알고리즘을 끔. 여러 패킷은 이미 한 번의 쓰기로 묶어 보냄
            boost::system::error_code ec;
            socket.set_option(boost::asio::ip::tcp::no_delay(true), ec);
        }

        // 서버가 수락한 소켓의 핸드셰이크. TCP는 할 것이 없어 바로 성공으로 알림
        // handler(ec, 프록시가 알려 준 접속자 주소). TCP에는 머리글이 없으므로 늘 빈 문자열
        template <typename Handler>
        static void asyncAccept(Socket &socket, std::chrono::seconds /*timeout*/, std::string /*realIpHeader*/,
                                Handler &&handler)
        {
            boost::asio::post(socket.get_executor(), [handler = std::forward<Handler>(handler)]() mutable {
                handler(boost::system::error_code{}, std::string{});
            });
        }

        // 클라이언트가 접속한 소켓의 핸드셰이크. TCP는 할 것이 없어 바로 성공으로 알림
        template <typename Handler>
        static void asyncHandshake(Socket &socket, const std::string & /*host*/, unsigned short /*port*/,
                                   Handler &&handler)
        {
            boost::asio::post(socket.get_executor(), [handler = std::forward<Handler>(handler)]() mutable {
                handler(boost::system::error_code{});
            });
        }

        template <typename Buffers, typename Handler>
        static void asyncReadSome(Socket &socket, const Buffers &buffers, Handler &&handler)
        {
            socket.async_read_some(buffers, std::forward<Handler>(handler));
        }

        template <typename Buffers, typename Handler>
        static void asyncWrite(Socket &socket, const Buffers &buffers, Handler &&handler)
        {
            boost::asio::async_write(socket, buffers, std::forward<Handler>(handler));
        }

        // 보낼 것이 끝났음을 알림(FIN). 상대도 끊으면 진행 중인 읽기가 eof로 끝남
        template <typename Handler> static void asyncCloseSend(Socket &socket, Handler &&handler)
        {
            boost::system::error_code ec;
            socket.shutdown(boost::asio::ip::tcp::socket::shutdown_send, ec);
            boost::asio::post(socket.get_executor(),
                              [handler = std::forward<Handler>(handler), ec]() mutable { handler(ec); });
        }

        // 읽기 오류가 상대의 정상 종료인지
        static bool isClosedByPeer(const boost::system::error_code &ec)
        {
            return ec == boost::asio::error::eof;
        }
    };
} // namespace realtimenet
