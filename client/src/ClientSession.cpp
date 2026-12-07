#include "ClientSession.hpp"

#include "MainEventQueue.hpp"
#include "ServerConnection.hpp"
#include "realtimenet/network/internal/ControlPackets.hpp"
#include "realtimenet/network/internal/PacketRouter.hpp"
#include "realtimenet/utility/internal/EngineLog.hpp"

#include <memory>
#include <utility>

namespace realtimenet
{
    ClientSession::ClientSession(PacketRouter &router, ServerConnection &connection, MainEventQueue &mainEvents,
                                 Handler onResumed, Handler onLost)
        : m_connection(connection), m_mainEvents(mainEvents), m_onResumed(std::move(onResumed)),
          m_onLost(std::move(onLost))
    {
        router.setControlHandler(
            ControlType::SessionStarted,
            [this](const std::shared_ptr<Connection> &, PacketReader &body) { return handleStarted(body); });
        router.setControlHandler(
            ControlType::SessionResumed,
            [this](const std::shared_ptr<Connection> &, PacketReader &body) { return handleResumed(body); });
        router.setControlHandler(
            ControlType::ResumeFailed,
            [this](const std::shared_ptr<Connection> &, PacketReader &body) { return handleResumeFailed(body); });
    }

    void ClientSession::resume()
    {
        if (!m_token.empty())
        {
            m_connection.send(control::make(ControlType::Resume, m_token));
        }
    }

    void ClientSession::logout()
    {
        if (!m_token.empty())
        {
            m_connection.send(control::make(ControlType::Logout));
        }
    }

    void ClientSession::clear()
    {
        m_token.clear();
    }

    bool ClientSession::handleStarted(PacketReader &body)
    {
        std::string token;

        if (!body.readString(token) || !body.isEnd() || token.size() != sessionTokenLength)
        {
            return false;
        }

        engineLogDebug("Session started");
        m_mainEvents.post([this, token = std::move(token)]() mutable { m_token = std::move(token); });
        return true;
    }

    bool ClientSession::handleResumed(PacketReader &body)
    {
        if (!body.isEnd())
        {
            return false;
        }

        engineLogInfo("Session resumed");
        m_mainEvents.post([this] { m_onResumed(); });
        return true;
    }

    bool ClientSession::handleResumeFailed(PacketReader &body)
    {
        if (!body.isEnd())
        {
            return false;
        }

        engineLogInfo("Session resume failed, login again");
        m_mainEvents.post([this] {
            clear();
            m_onLost();
        });
        return true;
    }
} // namespace realtimenet
