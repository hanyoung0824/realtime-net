#pragma once

#include <nlohmann/json_fwd.hpp>

#include <chrono>
#include <cstddef>
#include <initializer_list>
#include <string>

// 설정 JSON에서 값 하나를 읽음. 키가 없으면 기본값을 돌려주므로 설정 파일에는 바꿀 값만 적으면 됨
// 형식이 틀리면 nlohmann::json 예외, 범위가 틀리면 std::invalid_argument
// 0 이상 같은 의미상의 규칙은 각 설정의 validate()가 검사함
namespace realtimenet::config
{
    // 하위 영역. 없으면 빈 객체, 객체가 아니면 std::invalid_argument
    const nlohmann::json &readSection(const nlohmann::json &json, const char *key);

    // 모르는 키가 있으면 std::invalid_argument. 다 빼도 되는 설정이라 키 오타를 여기서 잡음
    void checkKeys(const nlohmann::json &json, std::initializer_list<const char *> knownKeys);

    std::string readString(const nlohmann::json &json, const char *key, const std::string &defaultValue);

    // 1~65535. unsigned short로 바로 받으면 범위를 넘는 값이 에러 없이 바뀌므로 int로 받아 검사
    unsigned short readPort(const nlohmann::json &json, const char *key, unsigned short defaultValue);

    // 1 이상. size_t로 바로 받으면 음수가 에러 없이 큰 값으로 바뀌므로 int64로 받아 검사
    std::size_t readPositive(const nlohmann::json &json, const char *key, std::size_t defaultValue);

    // 0 이상. 0을 "제한 없음" 같은 뜻으로 쓰는 개수
    std::size_t readCount(const nlohmann::json &json, const char *key, std::size_t defaultValue);

    double readNumber(const nlohmann::json &json, const char *key, double defaultValue);

    std::chrono::seconds readSeconds(const nlohmann::json &json, const char *key, std::chrono::seconds defaultValue);
} // namespace realtimenet::config
