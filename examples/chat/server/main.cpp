// 사용법: server [config]   (기본값: 실행 파일 옆의 server-config.jsonc)

#include "ChatServer.hpp"

int main(int argc, char *argv[])
{
    ChatServer server(argc > 1 ? argv[1] : "");
    return server.run();
}
