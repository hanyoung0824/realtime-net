#include "AppServerSample.hpp"

#include "ServerToClient.hpp"
#include "realtimenet/network/Connection.hpp"
#include "realtimenet/utility/Log.hpp"

#include <chrono>
#include <stdexcept>
#include <utility>

namespace
{
    // 입장, 퇴장 알림의 보낸 사람 이름
    constexpr const char *noticeSender = "Server";
} // namespace

AppServerSample::AppServerSample(std::string configPath) : Server(std::move(configPath), protocolVersion)
{
    registerHandler<c2s::Chat>([this](const auto &session, const c2s::Chat &packet) { handleChat(session, packet); });
    registerConnectionHandler<c2s::SetNickname>(
        [this](const auto &connection, const c2s::SetNickname &packet) { handleSetNickname(connection, packet); });

    // 타이머가 던진 예외에도 서버가 계속 도는지 확인하는 시나리오 테스트(task_exception)용
    addTimer(std::chrono::milliseconds(100), [this] {
        if (m_throwInTimer)
        {
            m_throwInTimer = false;
            throw std::runtime_error("test timer exception");
        }
    });
}

void AppServerSample::onStop()
{
    realtimenet::logInfo("Server stopped");
}

void AppServerSample::onSessionResumed(const std::shared_ptr<realtimenet::Session> &session)
{
    if (std::shared_ptr<User> user = m_users.find(session->getId()))
    {
        realtimenet::logInfo(user->getNickname(), " reconnected");
    }
}

void AppServerSample::onSessionDetached(const std::shared_ptr<realtimenet::Session> &session)
{
    if (std::shared_ptr<User> user = m_users.find(session->getId()))
    {
        realtimenet::logInfo(user->getNickname(), " disconnected, waiting for reconnect");
    }
}

void AppServerSample::onSessionEnded(const std::shared_ptr<realtimenet::Session> &session,
                                     realtimenet::SessionEndReason reason)
{
    std::shared_ptr<User> user = m_users.find(session->getId());

    if (!user)
    {
        return;
    }

    m_users.remove(user->getId());

    // 서버 종료 때는 모두 나가므로 알릴 필요 없음. 알리면 사용자 수의 제곱만큼 패킷이 나감
    if (reason != realtimenet::SessionEndReason::ServerStopped)
    {
        m_users.broadcast(s2c::ChatNotify(noticeSender, user->getNickname() + " left"));
    }
}

void AppServerSample::handleChat(const std::shared_ptr<realtimenet::Session> &session, const c2s::Chat &packet)
{
    std::shared_ptr<User> user = m_users.find(session->getId());

    if (!user)
    {
        return;
    }

    // 시나리오 테스트(task_exception)용 명령. 예외를 던지는 작업을 타이머와 post()로 넘김
    if (packet.message == "!throw-post")
    {
        post([] { throw std::runtime_error("test posted exception"); });
        return;
    }

    if (packet.message == "!throw-timer")
    {
        m_throwInTimer = true;
        return;
    }

    // 메시지마다 남기면 부하가 클 때 출력이 병목이 되므로 Debug
    realtimenet::logDebug(user->getNickname(), ": ", packet.message);

    m_users.broadcast(s2c::ChatNotify(user->getNickname(), packet.message));
}

void AppServerSample::handleSetNickname(const std::shared_ptr<realtimenet::Connection> &connection,
                                        const c2s::SetNickname &packet)
{
    NicknameResult result = NicknameResult::Ok;

    if (findSession(connection))
    {
        result = NicknameResult::AlreadySet;
    }
    else if (packet.nickname.empty())
    {
        result = NicknameResult::Empty;
    }
    else if (m_users.isNicknameTaken(packet.nickname))
    {
        result = NicknameResult::Duplicate;
    }

    if (result != NicknameResult::Ok)
    {
        connection->send(s2c::SetNicknameResult(result, ""));
        return;
    }

    std::shared_ptr<realtimenet::Session> session = startSession(connection);

    if (!session)
    {
        return;
    }

    std::shared_ptr<User> user = m_users.add(session, packet.nickname);
    realtimenet::logInfo(connection->getAddress(), " entered as ", packet.nickname);

    user->send(s2c::SetNicknameResult(NicknameResult::Ok, packet.nickname));
    m_users.broadcast(s2c::ChatNotify(noticeSender, packet.nickname + " joined"), user.get());
}
