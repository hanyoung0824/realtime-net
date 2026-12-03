// 사용법: server [config]   (기본값: 실행 파일 옆의 server-config.jsonc)

#include "ChatServer.hpp"
#include "realtimenet/server/ServerSettings.hpp"

#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>

int main(int argc, char *argv[])
{
    const std::filesystem::path configPath = argc > 1
                                                 ? std::filesystem::path(argv[1])
                                                 : std::filesystem::path(argv[0]).parent_path() / "server-config.jsonc";

    std::optional<realtimenet::ServerSettings> settings;

    // 설정을 읽는 동안의 오류는 로그를 시작하기 전이라 직접 출력. 메시지에 경로가 들어 있음
    try
    {
        settings = realtimenet::ServerSettings::fromFile(configPath);
    }
    catch (const std::exception &e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }

    ChatServer server(*settings);
    return server.run();
}
