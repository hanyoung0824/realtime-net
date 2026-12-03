// 사용법: server [config]   (기본값: 실행 파일 옆의 server-config.jsonc)

#include "ChatServer.hpp"
#include "ChatServerSettings.hpp"
#include "realtimenet/server/ServerSettings.hpp"
#include "realtimenet/utility/JsonConfig.hpp"

#include <exception>
#include <filesystem>
#include <iostream>

int main(int argc, char *argv[])
{
    const std::filesystem::path configPath = argc > 1
                                                 ? std::filesystem::path(argv[1])
                                                 : std::filesystem::path(argv[0]).parent_path() / "server-config.jsonc";

    realtimenet::ServerSettings engineSettings;
    ChatServerSettings chatSettings;

    // 설정을 읽는 동안의 오류는 로그를 시작하기 전이라 직접 출력
    try
    {
        const nlohmann::json file = realtimenet::loadJsonFile(configPath);
        engineSettings = realtimenet::ServerSettings::fromJson(file);
        chatSettings = ChatServerSettings::fromJson(file);
    }
    catch (const std::exception &e)
    {
        std::cerr << configPath.string() << ": " << e.what() << '\n';
        return 1;
    }

    ChatServer server(engineSettings, chatSettings);
    return server.run();
}
