// 사용법: client [config]   (기본값: 실행 파일 옆의 client-config.jsonc)

#include "AppClientSample.hpp"

#include <iostream>

int main(int argc, char *argv[])
{
    AppClientSample client(argc > 1 ? argv[1] : "");
    const int result = client.run();

    if (result == 0)
    {
        std::cout << "Disconnected\n";
    }

    return result;
}
