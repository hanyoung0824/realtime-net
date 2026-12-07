#include "realtimenet/client/Client.hpp"

#include "ClientSession.hpp"
#include "ClientTransportFactory.hpp"
#include "MainEventQueue.hpp"
#include "NetworkThread.hpp"
#include "ReconnectTimer.hpp"
#include "ServerConnection.hpp"
#include "realtimenet/network/internal/ControlPackets.hpp"
#include "realtimenet/network/internal/PacketRouter.hpp"
#include "realtimenet/utility/internal/ConfigPath.hpp"
#include "realtimenet/utility/internal/EngineLog.hpp"
#include "realtimenet/utility/internal/Logger.hpp"

#include <boost/asio/any_io_executor.hpp>

#include <chrono>
#include <exception>
#include <future>
#include <iostream>
#include <memory>
#include <optional>
#include <utility>

namespace realtimenet
{
    namespace
    {
        // 서버가 이유를 알리지 않고 끊겼으면 다시 접속할 수 있음
        bool isReconnectable(std::optional<DisconnectReason> reason)
        {
            return !reason || canReconnectAfter(*reason);
        }
    } // namespace

    Client::Client(std::string configPath, std::uint16_t protocolVersion)
        : m_networkThread(std::make_unique<NetworkThread>()), m_mainEvents(std::make_unique<MainEventQueue>()),
          m_packetRouter(std::make_unique<PacketRouter>()), m_configPath(std::move(configPath)),
          m_protocolVersion(protocolVersion)
    {
    }

    Client::~Client()
    {
        stopNetworkThread();
    }

    void Client::send(const PacketBase &packet)
    {
        if (!m_serverConnection)
        {
            return;
        }

        if (auto buffer = packet.serialize())
        {
            m_serverConnection->send(std::move(buffer));
        }
    }

    bool Client::isConnected() const
    {
        return m_connectionState == ConnectionState::Connected;
    }

    void Client::quit()
    {
        m_quitRequested = true;
        m_mainEvents->wake();
    }

    int Client::run()
    {
        Logger::installTerminateHandler();

        if (!m_settings && !loadSettings())
        {
            return 1;
        }

        const ScopedLogging logging(m_settings->log);

        if (!logging.isStarted())
        {
            return 1;
        }

        if (!canRun())
        {
            return 1;
        }

        m_started = true;
        onStart();

        if (!createComponents())
        {
            return stopWithError();
        }

        if (!connectFirst())
        {
            return stopWithError();
        }

        runMainLoop();
        shutdown();
        return 0;
    }

    bool Client::canRun() const
    {
        if (m_started)
        {
            engineLogError("run() can only be called once");
            return false;
        }

        return true;
    }

    bool Client::connectFirst()
    {
        m_connectionState = ConnectionState::Connecting;

        auto result = std::make_shared<std::promise<bool>>();
        std::future<bool> connected = result->get_future();
        m_serverConnection->connect([result](bool success) { result->set_value(success); });
        m_networkThread->start();
        return connected.get();
    }

    void Client::runMainLoop()
    {
        std::chrono::steady_clock::time_point nextTick = std::chrono::steady_clock::now();

        while (!m_quitRequested)
        {
            m_mainEvents->processAll();

            const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();

            if (now >= nextTick)
            {
                reconnectIfDue(now);
                onUpdate();
                nextTick += m_settings->tickInterval;

                // 응용이 오래 걸려 밀렸으면 쌓인 틱을 몰아서 돌리지 않음
                if (nextTick < now)
                {
                    nextTick = now + m_settings->tickInterval;
                }
            }

            m_mainEvents->waitUntil(nextTick);
        }
    }

    void Client::shutdown()
    {
        // 종료 중에 온 이벤트로 다시 접속하지 않게 함
        m_connectionState = ConnectionState::Disconnected;
        m_session->logout();
        stopNetworkThread();
        // 연결이 닫힌 일까지 응용에 알림
        m_mainEvents->processAll();
    }

    int Client::stopWithError()
    {
        m_connectionState = ConnectionState::Disconnected;
        stopNetworkThread();
        return 1;
    }

    bool Client::loadSettings()
    {
        try
        {
            m_settings = ClientSettings::fromFile(resolveConfigPath(m_configPath, "client-config.jsonc"));
            return true;
        }
        catch (const std::exception &e)
        {
            std::cerr << e.what() << '\n';
            return false;
        }
    }

    bool Client::createComponents()
    {
        const boost::asio::any_io_executor executor = m_networkThread->getExecutor();

        std::unique_ptr<ClientTransport> transport = makeClientTransport(executor, *m_settings);

        if (!transport)
        {
            engineLogError("Unsupported transport");
            return false;
        }

        m_serverConnection = std::make_unique<ServerConnection>(
            executor, std::move(transport), *m_settings, *m_packetRouter,
            [this] { postToMain([this] { handleConnected(); }); },
            [this](std::optional<DisconnectReason> reason) {
                postToMain([this, reason] { handleDisconnected(reason); });
            });

        m_reconnectTimer = std::make_unique<ReconnectTimer>(m_settings->reconnectMaxDelay);
        m_session = std::make_unique<ClientSession>(
            *m_packetRouter, *m_serverConnection, *m_mainEvents, [this] { onSessionResumed(); },
            [this] { onSessionLost(); });
        return true;
    }

    void Client::stopNetworkThread()
    {
        if (!m_networkThread->isRunning())
        {
            return;
        }

        m_serverConnection->close();
        m_networkThread->finish();
    }

    void Client::handleConnected()
    {
        // 나가는 중에 붙은 연결은 곧 닫히므로 응용에 알리지 않음
        if (m_connectionState != ConnectionState::Connecting)
        {
            return;
        }

        m_connectionState = ConnectionState::Connected;
        m_reconnectTimer->reset();
        m_serverConnection->send(control::clientHello(control::ClientHello{engineProtocolVersion, m_protocolVersion}));
        m_session->resume();
        m_connectionAnnounced = true;
        onConnected();
    }

    void Client::handleConnectFailed()
    {
        // 나가는 중이면 다시 시도하지 않음
        if (m_connectionState != ConnectionState::Connecting)
        {
            return;
        }

        m_connectionState = ConnectionState::WaitingReconnect;
        m_reconnectTimer->startNext(std::chrono::steady_clock::now());
    }

    void Client::handleDisconnected(std::optional<DisconnectReason> reason)
    {
        const DisconnectInfo info{reason, shouldReconnect(reason)};

        if (!isReconnectable(reason))
        {
            m_session->clear();
        }

        if (m_connectionState == ConnectionState::Connected)
        {
            m_connectionState = info.willReconnect ? ConnectionState::WaitingReconnect : ConnectionState::Disconnected;
        }

        if (std::exchange(m_connectionAnnounced, false))
        {
            onDisconnected(info);
        }

        if (info.willReconnect)
        {
            m_reconnectTimer->startNext(std::chrono::steady_clock::now());
        }
    }

    bool Client::shouldReconnect(std::optional<DisconnectReason> reason) const
    {
        // 나가는 중이면 Connected가 아니므로 다시 접속하지 않음
        return m_connectionState == ConnectionState::Connected && isReconnectable(reason) &&
               m_settings->reconnectMaxDelay.count() > 0;
    }

    void Client::reconnectIfDue(std::chrono::steady_clock::time_point now)
    {
        if (m_connectionState != ConnectionState::WaitingReconnect || !m_reconnectTimer->isDue(now))
        {
            return;
        }

        m_connectionState = ConnectionState::Connecting;
        m_serverConnection->connect([this](bool connected) {
            if (!connected)
            {
                postToMain([this] { handleConnectFailed(); });
            }
        });
    }

    bool Client::addPacketDispatcher(std::uint16_t id, detail::PacketDispatcher dispatcher)
    {
        if (m_started)
        {
            engineLogError("registerHandler() must be called before run()");
            return false;
        }

        return m_packetRouter->addDispatcher(id, std::move(dispatcher));
    }

    void Client::runPacketHandler(std::uint16_t packetId, const std::function<void()> &handle)
    {
        try
        {
            handle();
        }
        catch (const std::exception &e)
        {
            engineLogError("Exception while handling packet id ", packetId, ": ", e.what());
            m_serverConnection->close();
        }
        catch (...)
        {
            engineLogError("Unknown exception while handling packet id ", packetId);
            m_serverConnection->close();
        }
    }

    void Client::postToMain(std::function<void()> event)
    {
        m_mainEvents->post(std::move(event));
    }
} // namespace realtimenet
