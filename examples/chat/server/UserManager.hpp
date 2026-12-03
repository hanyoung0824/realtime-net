#pragma once

#include "User.hpp"
#include "realtimenet/network/packet/Packet.hpp"
#include "realtimenet/server/Session.hpp"

#include <memory>
#include <string>
#include <unordered_map>

// io_context 스레드 하나에서만 쓰므로 잠금 없음
class UserManager
{
public:
    UserManager() = default;

    UserManager(const UserManager &) = delete;
    UserManager &operator=(const UserManager &) = delete;

    std::shared_ptr<User> add(const std::shared_ptr<realtimenet::Session> &session, std::string nickname,
                              realtimenet::TokenBucket chatLimit);

    void remove(realtimenet::Session::SessionId id);

    std::shared_ptr<User> find(realtimenet::Session::SessionId id) const;

    bool isNicknameTaken(const std::string &nickname) const;

    void broadcast(const realtimenet::PacketBase &packet, const User *except = nullptr);

private:
    std::unordered_map<realtimenet::Session::SessionId, std::shared_ptr<User>> m_users;
};
