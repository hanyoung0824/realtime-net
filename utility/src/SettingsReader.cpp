#include "realtimenet/utility/SettingsReader.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace realtimenet::config
{
    const nlohmann::json &readSection(const nlohmann::json &json, const char *key)
    {
        static const nlohmann::json empty = nlohmann::json::object();
        const auto found = json.find(key);

        if (found == json.end())
        {
            return empty;
        }

        if (!found->is_object())
        {
            throw std::invalid_argument(std::string(key) + " must be an object");
        }

        return *found;
    }

    void checkKeys(const nlohmann::json &json, std::initializer_list<const char *> knownKeys)
    {
        for (const auto &[key, value] : json.items())
        {
            const bool known = std::any_of(knownKeys.begin(), knownKeys.end(),
                                           [&key](const char *knownKey) { return key == knownKey; });

            if (!known)
            {
                throw std::invalid_argument("unknown key \"" + key + "\"");
            }
        }
    }

    std::string readString(const nlohmann::json &json, const char *key, const std::string &defaultValue)
    {
        return json.contains(key) ? json.at(key).get<std::string>() : defaultValue;
    }

    unsigned short readPort(const nlohmann::json &json, const char *key, unsigned short defaultValue)
    {
        if (!json.contains(key))
        {
            return defaultValue;
        }

        const int port = json.at(key).get<int>();

        if (port <= 0 || port > 65535)
        {
            throw std::invalid_argument(std::string(key) + " must be between 1 and 65535");
        }

        return static_cast<unsigned short>(port);
    }

    std::size_t readPositive(const nlohmann::json &json, const char *key, std::size_t defaultValue)
    {
        if (!json.contains(key))
        {
            return defaultValue;
        }

        const std::int64_t value = json.at(key).get<std::int64_t>();

        if (value <= 0)
        {
            throw std::invalid_argument(std::string(key) + " must be positive");
        }

        return static_cast<std::size_t>(value);
    }

    std::size_t readCount(const nlohmann::json &json, const char *key, std::size_t defaultValue)
    {
        if (!json.contains(key))
        {
            return defaultValue;
        }

        const std::int64_t value = json.at(key).get<std::int64_t>();

        if (value < 0)
        {
            throw std::invalid_argument(std::string(key) + " must not be negative");
        }

        return static_cast<std::size_t>(value);
    }

    double readNumber(const nlohmann::json &json, const char *key, double defaultValue)
    {
        return json.contains(key) ? json.at(key).get<double>() : defaultValue;
    }

    std::chrono::seconds readSeconds(const nlohmann::json &json, const char *key, std::chrono::seconds defaultValue)
    {
        return json.contains(key) ? std::chrono::seconds(json.at(key).get<std::int64_t>()) : defaultValue;
    }
} // namespace realtimenet::config
