#pragma once

#include <filesystem>
#include <string>

namespace realtimenet
{
    // path가 비어 있으면 실행 파일과 같은 폴더의 defaultName. 실행 파일 위치를 모르면 현재 폴더 기준
    std::filesystem::path resolveConfigPath(const std::string &path, const char *defaultName);
} // namespace realtimenet
