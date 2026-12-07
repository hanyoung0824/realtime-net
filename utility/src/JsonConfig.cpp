#include "realtimenet/utility/JsonConfig.hpp"

#include <fstream>
#include <stdexcept>

namespace realtimenet
{
    nlohmann::json loadJsonFile(const std::filesystem::path &path)
    {
        std::ifstream file(path);

        if (!file)
        {
            throw std::runtime_error("cannot open file");
        }

        nlohmann::json json;

        try
        {
            // 설정 파일에 설명을 달 수 있도록 // 와 /* */ 주석을 허용함
            json = nlohmann::json::parse(file, nullptr, true, true);
        }
        catch (const nlohmann::json::exception &e)
        {
            throw std::runtime_error(e.what());
        }

        if (!json.is_object())
        {
            throw std::runtime_error("top level must be an object");
        }

        return json;
    }
} // namespace realtimenet
