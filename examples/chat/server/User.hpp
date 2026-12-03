#pragma once

#include "realtimenet/network/packet/Packet.hpp"
#include "realtimenet/server/Session.hpp"
#include "realtimenet/utility/TokenBucket.hpp"

#include <memory>
#include <string>

// 닉네임을 정해 입장한 사용자. 세션에 묶이므로 재접속해도 유지됨
class User
{
public:
    User(std::shared_ptr<realtimenet::Session> session, std::string nickname, realtimenet::TokenBucket chatLimit);

    realtimenet::Session::SessionId getId() const
    {
        return m_session->getId();
    }

    const std::string &getNickname() const
    {
        return m_nickname;
    }

    void send(const realtimenet::PacketBase &packet);

    void send(std::shared_ptr<const realtimenet::PacketBuffer> buffer);

    // 채팅 한 번을 보내도 되는지. 너무 빠르면 false
    bool tryChat()
    {
        return m_chatLimit.tryTake();
    }

private:
    std::shared_ptr<realtimenet::Session> m_session;
    const std::string m_nickname;
    realtimenet::TokenBucket m_chatLimit;
};
