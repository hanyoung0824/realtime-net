#pragma once

#include "realtimenet/network/packet/Packet.hpp"
#include "realtimenet/server/Session.hpp"

#include <memory>
#include <string>

// 닉네임을 정해 입장한 사용자. 세션에 묶이므로 재접속해도 유지됨
class User
{
public:
    User(std::shared_ptr<realtimenet::Session> session, std::string nickname);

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

private:
    std::shared_ptr<realtimenet::Session> m_session;
    const std::string m_nickname;
};
