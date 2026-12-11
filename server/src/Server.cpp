#include "realtimenet/server/Server.hpp"

#include "ConnectionManager.hpp"
#include "GuardedTask.hpp"
#include "RepeatingTimer.hpp"
#include "ServerMonitor.hpp"
#include "SessionManager.hpp"
#include "ShutdownSignalHandler.hpp"
#include "realtimenet/network/ConnectionEvents.hpp"
#include "realtimenet/network/ControlPackets.hpp"
#include "realtimenet/network/PacketRouter.hpp"
#include "realtimenet/utility/ConfigPath.hpp"
#include "realtimenet/utility/EngineLog.hpp"
#include "realtimenet/utility/Logger.hpp"

#include <boost/asio/io_context.hpp>
#include <boost/asio/post.hpp>

#include <exception>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <utility>

namespace realtimenet
{
    Server::Server(std::string configPath, std::uint16_t protocolVersion)
        : m_ioContext(std::make_unique<boost::asio::io_context>()), m_packetRouter(std::make_unique<PacketRouter>()),
          m_configPath(std::move(configPath)), m_protocolVersion(protocolVersion)
    {
    }

    Server::~Server() = default;

    bool Server::addPacketDispatcher(std::uint16_t id, detail::PacketDispatcher dispatcher)
    {
        if (m_state != State::Idle)
        {
            engineLogError("registerHandler() must be called before run()");
            return false;
        }

        return m_packetRouter->addDispatcher(id, std::move(dispatcher));
    }

    bool Server::addSessionDispatcher(std::uint16_t id, detail::TargetDispatcher<Session> dispatcher)
    {
        return addPacketDispatcher(id, [this, dispatcher = std::move(dispatcher)](
                                           const std::shared_ptr<Connection> &connection, PacketReader &body) {
            std::shared_ptr<Session> session = findSession(connection);

            if (!session)
            {
                // 연결은 유지하고 패킷만 버림
                static thread_local LogThrottle throttle;
                engineLogThrottled(throttle, LogLevel::Warning, "Packet before login from ", connection->getAddress(),
                                   ", dropped");
                return true;
            }

            return dispatcher(session, body);
        });
    }

    void Server::addTimer(std::chrono::milliseconds interval, std::function<void()> task)
    {
        if (m_state != State::Idle && m_state != State::Starting)
        {
            engineLogError("addTimer() must be called before the server is running");
            return;
        }

        if (interval.count() <= 0 || !task)
        {
            engineLogError("addTimer() needs a positive interval and a task");
            return;
        }

        m_timers.push_back(std::make_unique<RepeatingTimer>(m_ioContext->get_executor(), interval, std::move(task)));
    }

    std::shared_ptr<Session> Server::startSession(const std::shared_ptr<Connection> &connection)
    {
        if (!m_sessionManager)
        {
            engineLogError("startSession() must be called while the server is running");
            return nullptr;
        }

        return m_sessionManager->startSession(connection);
    }

    std::shared_ptr<Session> Server::findSession(const std::shared_ptr<Connection> &connection) const
    {
        return m_sessionManager ? m_sessionManager->find(*connection) : nullptr;
    }

    int Server::run()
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

        // 멈춘 io_context에 남은 핸들러는 이미 사라진 객체를 가리킬 수 있어 다시 돌리지 않음
        if (m_state != State::Idle)
        {
            engineLogError("run() can only be called once");
            return 1;
        }

        changeState(State::Starting);
        onStart();
        createComponents();
        const bool started = m_connectionManager->start();

        if (started)
        {
            runUntilStopped();
        }

        destroyComponents();
        changeState(State::Stopped);
        return started ? 0 : 1;
    }

    const char *Server::toString(State state)
    {
        switch (state)
        {
            case State::Idle:
                return "Idle";
            case State::Starting:
                return "Starting";
            case State::Running:
                return "Running";
            case State::Stopping:
                return "Stopping";
            case State::Stopped:
                return "Stopped";
        }

        return "Unknown";
    }

    bool Server::canChange(State from, State to)
    {
        switch (to)
        {
            case State::Idle:
                return false;
            case State::Starting:
                return from == State::Idle;
            case State::Running:
                return from == State::Starting;
            case State::Stopping:
                return from == State::Running;
            // 첫 종료 처리가 시작되기 전에 두 번째 신호가 오면 Running에서 바로 멈춤
            case State::Stopped:
                return from == State::Starting || from == State::Running || from == State::Stopping;
        }

        return false;
    }

    void Server::changeState(State next)
    {
        const State current = m_state;

        if (!canChange(current, next))
        {
            engineLogError("Unexpected server state change: ", toString(current), " -> ", toString(next));
        }

        engineLogDebug("Server state: ", toString(current), " -> ", toString(next));
        m_state = next;
    }

    bool Server::loadSettings()
    {
        try
        {
            m_settings = ServerSettings::fromFile(resolveConfigPath(m_configPath, "server-config.jsonc"));
            return true;
        }
        catch (const std::exception &e)
        {
            std::cerr << e.what() << '\n';
            return false;
        }
    }

    void Server::createComponents()
    {
        const boost::asio::any_io_executor executor = m_ioContext->get_executor();

        m_monitor = std::make_unique<ServerMonitor>(executor, m_settings->statsInterval, [this] {
            return ServerMonitor::SessionCounts{m_sessionManager->getSessionCount(),
                                                m_sessionManager->getDetachedCount()};
        });

        m_sessionManager = std::make_unique<SessionManager>(
            executor, m_settings->session.resumeTimeout,
            SessionManager::Callbacks{
                [this](const std::shared_ptr<Session> &session) { handleSessionStarted(session); },
                [this](const std::shared_ptr<Session> &session) { handleSessionResumed(session); },
                [this](const std::shared_ptr<Session> &session) { onSessionDetached(session); },
                [this](const std::shared_ptr<Session> &session, SessionEndReason reason) {
                    onSessionEnded(session, reason);
                },
            });
        m_packetRouter->setControlHandler(ControlType::Resume,
                                          [this](const std::shared_ptr<Connection> &connection, PacketReader &body) {
                                              return handleResume(connection, body);
                                          });
        m_packetRouter->setControlHandler(ControlType::Logout,
                                          [this](const std::shared_ptr<Connection> &connection, PacketReader &body) {
                                              return handleLogout(connection, body);
                                          });

        m_connectionManager = std::make_unique<ConnectionManager>(
            executor, *m_settings, m_protocolVersion, m_monitor->getStats(),
            std::make_shared<const ConnectionEvents>(
                [this](const std::shared_ptr<Connection> &connection) { onConnected(connection); },
                [this](const std::shared_ptr<Connection> &connection, std::span<const std::uint8_t> data) {
                    return m_packetRouter->processReceived(connection, data);
                },
                [this](const std::shared_ptr<Connection> &connection) { handleDisconnected(connection); }));
        m_packetRouter->setPacketFilter([this](const std::shared_ptr<Connection> &connection, std::uint16_t packetId) {
            return m_connectionManager->allowPacket(connection, packetId);
        });
        m_packetRouter->setControlHandler(ControlType::ClientHello,
                                          [this](const std::shared_ptr<Connection> &connection, PacketReader &body) {
                                              return m_connectionManager->handleClientHello(connection, body);
                                          });
    }

    void Server::runUntilStopped()
    {
        m_shutdownSignalHandler = std::make_unique<ShutdownSignalHandler>(
            m_ioContext->get_executor(), [this] { stop(); }, [this] { forceStop(); });
        m_monitor->start();

        for (const auto &timer : m_timers)
        {
            timer->start();
        }

        changeState(State::Running);
        m_ioContext->run();
        onStop();
    }

    void Server::destroyComponents()
    {
        m_shutdownSignalHandler.reset();
        m_timers.clear();
        m_connectionManager.reset();
        m_sessionManager.reset();
        m_monitor.reset();
    }

    void Server::stop()
    {
        if (m_stopRequested.exchange(true))
        {
            return;
        }

        boost::asio::post(*m_ioContext, [this] { gracefulStop(); });
    }

    void Server::post(std::function<void()> task)
    {
        boost::asio::post(*m_ioContext, [task = std::move(task)] {
            static thread_local LogThrottle throttle;
            runGuarded("posted task", throttle, task);
        });
    }

    void Server::gracefulStop()
    {
        engineLogInfo("Server shutting down");
        changeState(State::Stopping);
        m_monitor->stop();

        for (const auto &timer : m_timers)
        {
            timer->stop();
        }

        m_connectionManager->stopAccepting();
        // 세션을 먼저 끝내야 재접속 대기 타이머가 남지 않고, 응용이 onSessionEnded에서 보낸 패킷도 연결과 함께 전송됨
        // 세션이 있는 연결은 여기서 ServerShutdown을 받고 닫히기 시작함
        m_sessionManager->stop();
        // 정리는 모두 이 안에서 끝남. 연결이 다 닫힌 뒤 남는 것은 하트비트 타이머 같은 필요 없는 대기뿐이라 바로 멈춤
        m_connectionManager->closeAll(control::disconnect(DisconnectReason::ServerShutdown),
                                      [this] { m_ioContext->stop(); });
    }

    void Server::forceStop()
    {
        m_ioContext->stop();
    }

    void Server::handleDisconnected(const std::shared_ptr<Connection> &connection)
    {
        onDisconnected(connection);
        m_sessionManager->onConnectionClosed(*connection);
    }

    void Server::handleSessionStarted(const std::shared_ptr<Session> &session)
    {
        m_connectionManager->onLoggedIn(*session->getConnection());
        onSessionStarted(session);
    }

    void Server::handleSessionResumed(const std::shared_ptr<Session> &session)
    {
        m_connectionManager->onLoggedIn(*session->getConnection());
        onSessionResumed(session);
    }

    bool Server::handleResume(const std::shared_ptr<Connection> &connection, PacketReader &body)
    {
        std::string token;

        if (!m_connectionManager->isHandshakeDone(*connection) || !body.readString(token) || !body.isEnd() ||
            token.size() != sessionTokenLength)
        {
            return false;
        }

        m_sessionManager->resume(connection, token);
        return true;
    }

    bool Server::handleLogout(const std::shared_ptr<Connection> &connection, PacketReader &body)
    {
        if (!body.isEnd())
        {
            return false;
        }

        m_sessionManager->logout(*connection);
        return true;
    }
} // namespace realtimenet
