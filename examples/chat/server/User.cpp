#include "User.hpp"

#include <utility>

User::User(std::shared_ptr<realtimenet::Session> session, std::string nickname, realtimenet::TokenBucket chatLimit)
    : m_session(std::move(session)), m_nickname(std::move(nickname)), m_chatLimit(chatLimit)
{
}

void User::send(const realtimenet::PacketBase &packet)
{
    m_session->send(packet);
}

void User::send(std::shared_ptr<const realtimenet::PacketBuffer> buffer)
{
    m_session->send(std::move(buffer));
}
