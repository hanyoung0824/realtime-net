#include "realtimenet/client/ClientSettings.hpp"

#include "realtimenet/utility/JsonConfig.hpp"
#include "realtimenet/utility/SettingsReader.hpp"

#include <nlohmann/json.hpp>

#include <exception>
#include <optional>
#include <stdexcept>
#include <string>

namespace realtimenet
{
    void ClientSettings::validate() const
    {
        if (host.empty())
        {
            throw std::invalid_argument("host must not be empty");
        }

        if (port == 0)
        {
            throw std::invalid_argument("port must be between 1 and 65535");
        }

        if (closeTimeout.count() < 0)
        {
            throw std::invalid_argument("closeTimeoutSeconds must not be negative");
        }

        if (connectTimeout.count() <= 0)
        {
            throw std::invalid_argument("connectTimeoutSeconds must be positive");
        }

        if (reconnectMaxDelay.count() < 0)
        {
            throw std::invalid_argument("reconnectMaxDelaySeconds must not be negative");
        }

        if (tickInterval.count() <= 0)
        {
            throw std::invalid_argument("tickIntervalMs must be positive");
        }

        log.validate();
    }

    ClientSettings ClientSettings::fromJson(const nlohmann::json &file)
    {
        ClientSettings settings;

        try
        {
            const nlohmann::json &network = config::readSection(file, "network");
            config::checkKeys(network, {"transport", "host", "port", "closeTimeoutSeconds", "connectTimeoutSeconds",
                                        "reconnectMaxDelaySeconds", "tickIntervalMs"});

            if (network.contains("transport"))
            {
                const std::optional<TransportType> transport =
                    parseTransportType(network.at("transport").get<std::string>());

                if (!transport)
                {
                    throw std::invalid_argument("transport must be one of: " + std::string(transportTypeNames));
                }

                settings.transport = *transport;
            }

            settings.host = config::readString(network, "host", settings.host);
            settings.port = config::readPort(network, "port", settings.port);
            settings.closeTimeout = config::readSeconds(network, "closeTimeoutSeconds", settings.closeTimeout);
            settings.connectTimeout = config::readSeconds(network, "connectTimeoutSeconds", settings.connectTimeout);
            settings.reconnectMaxDelay =
                config::readSeconds(network, "reconnectMaxDelaySeconds", settings.reconnectMaxDelay);
            settings.tickInterval = std::chrono::milliseconds(config::readPositive(
                network, "tickIntervalMs", static_cast<std::size_t>(settings.tickInterval.count())));
            settings.validate();
        }
        catch (const std::exception &e)
        {
            throw std::runtime_error(std::string("invalid network settings: ") + e.what());
        }

        settings.log = LogSettings::fromJson(file);
        return settings;
    }

    ClientSettings ClientSettings::fromFile(const std::filesystem::path &path)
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
