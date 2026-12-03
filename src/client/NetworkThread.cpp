#include "NetworkThread.hpp"

namespace realtimenet
{
    boost::asio::any_io_executor NetworkThread::getExecutor()
    {
        return m_ioContext.get_executor();
    }

    bool NetworkThread::isRunning() const
    {
        return m_thread.joinable();
    }

    void NetworkThread::start()
    {
        m_workGuard.emplace(m_ioContext.get_executor());
        m_thread = std::thread([this] { m_ioContext.run(); });
    }

    void NetworkThread::finish()
    {
        m_workGuard.reset();
        m_thread.join();
    }
} // namespace realtimenet
