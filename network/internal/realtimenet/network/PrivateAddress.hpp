#pragma once

#include <boost/asio/ip/address.hpp>

namespace realtimenet
{
    // 같은 머신, 도커 망, 내부망 주소인지. 루프백, 10/8, 172.16/12, 192.168/16, fc00::/7, IPv4가 담긴 IPv6
    // 앞단 리버스 프록시를 믿을지, 주소별 연결 수 제한을 걸지 정할 때 씀
    inline bool isPrivateAddress(const boost::asio::ip::address &address)
    {
        if (address.is_v6())
        {
            const boost::asio::ip::address_v6 v6 = address.to_v6();

            if (v6.is_v4_mapped())
            {
                return isPrivateAddress(boost::asio::ip::make_address_v4(boost::asio::ip::v4_mapped, v6));
            }

            return v6.is_loopback() || (v6.to_bytes()[0] & 0xfe) == 0xfc;
        }

        const boost::asio::ip::address_v4::bytes_type bytes = address.to_v4().to_bytes();
        return bytes[0] == 10 || bytes[0] == 127 || (bytes[0] == 172 && (bytes[1] & 0xf0) == 16) ||
               (bytes[0] == 192 && bytes[1] == 168);
    }
} // namespace realtimenet
