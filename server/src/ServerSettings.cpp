#include "realtimenet/server/ServerSettings.hpp"

#include "realtimenet/utility/JsonConfig.hpp"
#include "realtimenet/utility/SettingsReader.hpp"

#include <nlohmann/json.hpp>

#include <exception>
#include <optional>
#include <stdexcept>
#include <string>

namespace realtimenet
{
    namespace
    {
        TransportType readTransport(const nlohmann::json &json, TransportType defaultValue)
        {
            if (!json.contains("transport"))
            {
                return defaultValue;
            }

            const std::optional<TransportType> transport = parseTransportType(json.at("transport").get<std::string>());

            if (!transport)
            {
                throw std::invalid_argument("transport must be one of: " + std::string(transportTypeNames));
            }

            return *transport;
        }
    } // namespace

    void SessionSettings::validate() const
    {
        if (resumeTimeout.count() < 0)
        {
            throw std::invalid_argument("session resumeTimeoutSeconds must not be negative");
        }
    }

    void ServerSettings::validate() const
    {
        if (port == 0)
        {
            throw std::invalid_argument("port must be between 1 and 65535");
        }

        if (closeTimeout.count() < 0)
        {
            throw std::invalid_argument("closeTimeoutSeconds must not be negative");
        }

        if (sendQueueLimit == 0)
        {
            throw std::invalid_argument("sendQueueLimitKB must be positive");
        }

        if (receivePacketsPerSecond <= 0)
        {
            throw std::invalid_argument("receiveLimit packetsPerSecond must be positive");
        }

        if (statsInterval.count() < 0)
        {
            throw std::invalid_argument("statsIntervalSeconds must not be negative");
        }

        if (loginTimeout.count() < 0)
        {
            throw std::invalid_argument("loginTimeoutSeconds must not be negative");
        }

        if (maxConnections == 0)
        {
            throw std::invalid_argument("maxConnections must be positive");
        }

        heartbeat.validate();
        session.validate();
        log.validate();
    }

    ServerSettings ServerSettings::fromJson(const nlohmann::json &file)
    {
        ServerSettings settings;

        try
        {
            const nlohmann::json &network = config::readSection(file, "network");
            config::checkKeys(network,
                              {"transport", "port", "heartbeat", "session", "closeTimeoutSeconds", "sendQueueLimitKB",
                               "receiveLimit", "statsIntervalSeconds", "loginTimeoutSeconds", "maxConnections"});

            const nlohmann::json &heartbeat = config::readSection(network, "heartbeat");
            config::checkKeys(heartbeat, {"intervalSeconds", "timeoutSeconds"});
            const nlohmann::json &session = config::readSection(network, "session");
            config::checkKeys(session, {"resumeTimeoutSeconds"});
            const nlohmann::json &receiveLimit = config::readSection(network, "receiveLimit");
            config::checkKeys(receiveLimit, {"packetsPerSecond"});

            settings.transport = readTransport(network, settings.transport);
            settings.port = config::readPort(network, "port", settings.port);
            settings.heartbeat.interval =
                config::readSeconds(heartbeat, "intervalSeconds", settings.heartbeat.interval);
            settings.heartbeat.timeout = config::readSeconds(heartbeat, "timeoutSeconds", settings.heartbeat.timeout);
            settings.session.resumeTimeout =
                config::readSeconds(session, "resumeTimeoutSeconds", settings.session.resumeTimeout);
            settings.closeTimeout = config::readSeconds(network, "closeTimeoutSeconds", settings.closeTimeout);
            settings.sendQueueLimit =
                config::readPositive(network, "sendQueueLimitKB", settings.sendQueueLimit / 1024) * 1024;
            settings.receivePacketsPerSecond =
                config::readNumber(receiveLimit, "packetsPerSecond", settings.receivePacketsPerSecond);
            settings.statsInterval = config::readSeconds(network, "statsIntervalSeconds", settings.statsInterval);
            settings.loginTimeout = config::readSeconds(network, "loginTimeoutSeconds", settings.loginTimeout);
            settings.maxConnections = config::readPositive(network, "maxConnections", settings.maxConnections);
            settings.validate();
        }
        catch (const std::exception &e)
        {
            throw std::runtime_error(std::string("invalid network settings: ") + e.what());
        }

        settings.log = LogSettings::fromJson(file);
        return settings;
    }

    ServerSettings ServerSettings::fromFile(const std::filesystem::path &path)
    {
        try
        {
            return fromJson(loadJsonFile(path));
        }
        catch (const std::exception &e)
        {
            throw std::runtime_error(path.string() + ": " + e.what());
        }
    }
} // namespace realtimenet
