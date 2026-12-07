#pragma once

#include "ServerTransport.hpp"
#include "realtimenet/network/internal/ConnectionEvents.hpp"
#include "realtimenet/network/internal/NetworkStats.hpp"
#include "realtimenet/server/ServerSettings.hpp"

#include <boost/asio/any_io_executor.hpp>

#include <memory>

namespace realtimenet
{
    // settings.transport에 맞는 구현을 만듦. 새 프로토콜은 여기에 추가
    std::unique_ptr<ServerTransport> makeServerTransport(boost::asio::any_io_executor executor,
                                                         const ServerSettings &settings,
                                                         std::shared_ptr<const ConnectionEvents> events,
                                                         std::shared_ptr<NetworkStats> stats,
                                                         ServerTransport::CanAccept canAccept);
} // namespace realtimenet
