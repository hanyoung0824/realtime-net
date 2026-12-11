#pragma once

#include "ClientToServer.hpp"
#include "UserManager.hpp"
#include "realtimenet/server/Server.hpp"

#include <memory>
#include <string>

// 닉네임 설정이 로그인 역할. 성공하면 세션을 시작하고 사용자를 세션에 묶음
class AppServerSample : public realtimenet::Server
{
public:
    // configPath가 비어 있으면 실행 파일 옆의 server-config.jsonc
    explicit AppServerSample(std::string configPath);

protected:
    void onStop() override;

    void onSessionResumed(const std::shared_ptr<realtimenet::Session> &session) override;

    void onSessionDetached(const std::shared_ptr<realtimenet::Session> &session) override;

    void onSessionEnded(const std::shared_ptr<realtimenet::Session> &session,
                        realtimenet::SessionEndReason reason) override;

private:
    void handleChat(const std::shared_ptr<realtimenet::Session> &session, const c2s::Chat &packet);

    void handleSetNickname(const std::shared_ptr<realtimenet::Connection> &connection, const c2s::SetNickname &packet);

private:
    UserManager m_users;
    // 시나리오 테스트(task_exception)용. 채팅 "!throw-timer"를 받으면 다음 타이머가 한 번 예외를 던짐
    bool m_throwInTimer = false;
};
