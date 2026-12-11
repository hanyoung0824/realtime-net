#pragma once

#include "realtimenet/network/PrivateAddress.hpp"

#include <boost/asio.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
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
        // handler(ec, 프록시가 알려 준 접속자 주소). realIpHeader가 비었거나 믿을 수 없으면 빈 문자열
        // 요청을 먼저 읽어 머리글을 본 뒤 그 요청으로 업그레이드함. 클라이언트는 응답을 받기 전에 프레임을 보내지 않으므로
        // 요청 뒤에 남는 바이트는 없음
        template <typename Handler>
        static void asyncAccept(Socket &socket, std::chrono::seconds timeout, std::string realIpHeader,
                                Handler &&handler)
        {
            namespace beast = boost::beast;

            // 업그레이드가 끝날 때까지 요청을 살려 둠
            struct Upgrade
            {
                beast::flat_buffer buffer;
                Request request;
            };

            auto upgrade = std::make_shared<Upgrade>();
            beast::get_lowest_layer(socket).expires_after(timeout);
            socket.set_option(
                beast::websocket::stream_base::decorator([](beast::websocket::response_type &response) {
                    response.set(beast::http::field::server, "realtime-net");
                }));
            beast::http::async_read(
                beast::get_lowest_layer(socket), upgrade->buffer, upgrade->request,
                [&socket, upgrade, realIpHeader = std::move(realIpHeader),
                 handler = std::forward<Handler>(handler)](const boost::system::error_code &ec, std::size_t) mutable {
                    if (ec)
                    {
                        beast::get_lowest_layer(socket).expires_never();
                        handler(ec, std::string{});
                        return;
                    }

                    std::string address = forwardedAddress(socket, upgrade->request, realIpHeader);
                    socket.async_accept(upgrade->request,
                                        [&socket, upgrade, address = std::move(address),
                                         handler = std::move(handler)](const boost::system::error_code &ec) mutable {
                                            beast::get_lowest_layer(socket).expires_never();
                                            handler(ec, std::move(address));
                                        });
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

    private:
        // 업그레이드 요청에는 본문이 없음
        using Request = boost::beast::http::request<boost::beast::http::empty_body>;

        // 상대가 사설 주소(앞단 프록시)일 때만 머리글의 IP 하나를 믿음. 없거나 IP가 아니면 빈 문자열
        static std::string forwardedAddress(Socket &socket, const Request &request, const std::string &header)
        {
            if (header.empty())
            {
                return {};
            }

            boost::system::error_code ec;
            const boost::asio::ip::tcp::endpoint peer = lowestLayer(socket).remote_endpoint(ec);

            if (ec || !isPrivateAddress(peer.address()))
            {
                return {};
            }

            std::string_view value = request[header];
            const std::size_t begin = value.find_first_not_of(" \t");
            const std::size_t end = value.find_last_not_of(" \t");
            value = begin == std::string_view::npos ? std::string_view{} : value.substr(begin, end - begin + 1);

            const boost::asio::ip::address address = boost::asio::ip::make_address(value, ec);
            return ec ? std::string{} : address.to_string();
        }
    };
} // namespace realtimenet
