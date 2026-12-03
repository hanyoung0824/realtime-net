#include "UserManager.hpp"

#include <utility>

std::shared_ptr<User> UserManager::add(const std::shared_ptr<realtimenet::Session> &session, std::string nickname,
                                       realtimenet::TokenBucket chatLimit)
{
    auto user = std::make_shared<User>(session, std::move(nickname), chatLimit);
    m_users[user->getId()] = user;
    return user;
}

void UserManager::remove(realtimenet::Session::SessionId id)
{
    m_users.erase(id);
}

std::shared_ptr<User> UserManager::find(realtimenet::Session::SessionId id) const
{
    const auto it = m_users.find(id);
    return it != m_users.end() ? it->second : nullptr;
}

bool UserManager::isNicknameTaken(const std::string &nickname) const
{
    for (const auto &[id, user] : m_users)
    {
        if (user->getNickname() == nickname)
        {
            return true;
        }
    }

    return false;
}

void UserManager::broadcast(const realtimenet::PacketBase &packet, const User *except)
{
    std::shared_ptr<const realtimenet::PacketBuffer> buffer = packet.serialize();

    if (!buffer)
    {
        return;
    }

    for (const auto &[id, user] : m_users)
    {
        if (user.get() != except)
        {
            user->send(buffer);
        }
    }
}
