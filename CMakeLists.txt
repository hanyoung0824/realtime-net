cmake_minimum_required(VERSION 3.25)
project(realtime_net LANGUAGES CXX)

find_package(boost_asio CONFIG REQUIRED)
find_package(boost_beast CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(Threads REQUIRED)

# 층 구조: utility, packet ← network ← server, client
# 공개 헤더는 include/realtimenet/<층>/에 두고 "realtimenet/<층>/이름.hpp"로 include
# src/<층>/은 엔진 안에서만 씀. 다른 층의 내부 헤더가 필요하면 *_internal 타깃을 링크
# 응용은 protocol이 realtimenet::packet, 서버가 realtimenet::server, 클라이언트가 tcp::client만 링크

set(INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include/realtimenet)
set(SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src)

# 빌드 속도용. 각 파일은 쓰는 헤더를 직접 include함
set(PCH_HEADERS
	<boost/asio.hpp>
	<boost/beast/core.hpp>
	<boost/beast/websocket.hpp>
	<nlohmann/json.hpp>
	<atomic>
	<chrono>
	<functional>
	<memory>
	<mutex>
	<optional>
	<span>
	<sstream>
	<string>
	<string_view>
	<vector>
)

function(realtime_net_add_layer target layer)
	add_library(${target} STATIC ${ARGN})
	target_include_directories(${target}
		PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
		PRIVATE ${SOURCE_DIR}/${layer}
	)
	target_compile_features(${target} PUBLIC cxx_std_20)
	if(MSVC)
		target_compile_options(${target} PRIVATE /utf-8)
	endif()
endfunction()

function(realtime_net_add_internal_headers target layer)
	add_library(${target} INTERFACE)
	target_include_directories(${target} INTERFACE ${SOURCE_DIR}/${layer})
endfunction()

# utility
realtime_net_add_layer(realtime_net_utility utility
	${INCLUDE_DIR}/utility/JsonConfig.hpp
	${INCLUDE_DIR}/utility/Log.hpp
	${INCLUDE_DIR}/utility/LogSettings.hpp
	${INCLUDE_DIR}/utility/TokenBucket.hpp
	${SOURCE_DIR}/utility/JsonConfig.cpp
	${SOURCE_DIR}/utility/ConfigPath.hpp
	${SOURCE_DIR}/utility/ConfigPath.cpp
	${SOURCE_DIR}/utility/EngineLog.hpp
	${SOURCE_DIR}/utility/Logger.hpp
	${SOURCE_DIR}/utility/Logger.cpp
	${SOURCE_DIR}/utility/LogSettings.cpp
	${SOURCE_DIR}/utility/SettingsReader.hpp
	${SOURCE_DIR}/utility/SettingsReader.cpp
	${SOURCE_DIR}/utility/TokenBucket.cpp
)
add_library(realtimenet::utility ALIAS realtime_net_utility)
# spdlog는 로거 구현에만 쓰고 공개 헤더에는 드러내지 않음
target_link_libraries(realtime_net_utility
	PUBLIC nlohmann_json::nlohmann_json Threads::Threads
	PRIVATE spdlog::spdlog
)
realtime_net_add_internal_headers(realtime_net_utility_internal utility)

# packet (응용 protocol이 연결 등을 몰라도 되도록 network와 별도 타깃)
realtime_net_add_layer(realtime_net_packet network/packet
	${INCLUDE_DIR}/network/packet/Packet.hpp
	${INCLUDE_DIR}/network/packet/PacketReader.hpp
	${INCLUDE_DIR}/network/packet/PacketWriter.hpp
	${SOURCE_DIR}/network/packet/Packet.cpp
	${SOURCE_DIR}/network/packet/PacketReader.cpp
	${SOURCE_DIR}/network/packet/PacketWriter.cpp
)
add_library(realtimenet::packet ALIAS realtime_net_packet)

# network
realtime_net_add_layer(realtime_net_network network
	${INCLUDE_DIR}/network/HeartbeatSettings.hpp
	${INCLUDE_DIR}/network/PacketDispatcher.hpp
	${INCLUDE_DIR}/network/TransportType.hpp
	${INCLUDE_DIR}/network/Connection.hpp
	${INCLUDE_DIR}/network/DisconnectReason.hpp
	${SOURCE_DIR}/network/PacketHeader.hpp
	${SOURCE_DIR}/network/ControlPackets.hpp
	${SOURCE_DIR}/network/ControlPackets.cpp
	${SOURCE_DIR}/network/PacketRouter.hpp
	${SOURCE_DIR}/network/PacketRouter.cpp
	${SOURCE_DIR}/network/ReceiveRateLimiter.hpp
	${SOURCE_DIR}/network/ReceiveRateLimiter.cpp
	${SOURCE_DIR}/network/ConnectionEvents.hpp
	${SOURCE_DIR}/network/ConnectionOptions.hpp
	${SOURCE_DIR}/network/HeartbeatChecker.hpp
	${SOURCE_DIR}/network/HeartbeatChecker.cpp
	${SOURCE_DIR}/network/NetworkStats.hpp
	${SOURCE_DIR}/network/StreamConnection.hpp
	${SOURCE_DIR}/network/StreamConnection.cpp
	${SOURCE_DIR}/network/TcpStream.hpp
	${SOURCE_DIR}/network/WebSocketStream.hpp
)
add_library(realtimenet::network ALIAS realtime_net_network)
target_link_libraries(realtime_net_network
	PUBLIC realtimenet::packet realtimenet::utility Boost::asio Boost::beast Threads::Threads
	PRIVATE realtime_net_utility_internal
)
if(WIN32)
	target_compile_definitions(realtime_net_network PUBLIC _WIN32_WINNT=0x0A00)
endif()
target_precompile_headers(realtime_net_network PRIVATE ${PCH_HEADERS})
realtime_net_add_internal_headers(realtime_net_network_internal network)

# server
realtime_net_add_layer(realtime_net_server server
	${INCLUDE_DIR}/server/Server.hpp
	${INCLUDE_DIR}/server/ServerSettings.hpp
	${INCLUDE_DIR}/server/Session.hpp
	${SOURCE_DIR}/server/ConnectionManager.hpp
	${SOURCE_DIR}/server/ConnectionManager.cpp
	${SOURCE_DIR}/server/Listener.hpp
	${SOURCE_DIR}/server/Listener.cpp
	${SOURCE_DIR}/server/LoginDeadline.hpp
	${SOURCE_DIR}/server/LoginDeadline.cpp
	${SOURCE_DIR}/server/Server.cpp
	${SOURCE_DIR}/server/ServerMonitor.hpp
	${SOURCE_DIR}/server/ServerMonitor.cpp
	${SOURCE_DIR}/server/ServerSettings.cpp
	${SOURCE_DIR}/server/ServerTransport.hpp
	${SOURCE_DIR}/server/ServerTransportFactory.hpp
	${SOURCE_DIR}/server/ServerTransportFactory.cpp
	${SOURCE_DIR}/server/StreamServerTransport.hpp
	${SOURCE_DIR}/server/StreamServerTransport.cpp
	${SOURCE_DIR}/server/SessionManager.hpp
	${SOURCE_DIR}/server/SessionManager.cpp
	${SOURCE_DIR}/server/ShutdownSignalHandler.hpp
	${SOURCE_DIR}/server/ShutdownSignalHandler.cpp
	${SOURCE_DIR}/server/ConnectionRegistry.hpp
	${SOURCE_DIR}/server/ConnectionRegistry.cpp
	${SOURCE_DIR}/server/ConnectionGuard.hpp
	${SOURCE_DIR}/server/ConnectionGuard.cpp
)
add_library(realtimenet::server ALIAS realtime_net_server)
target_link_libraries(realtime_net_server
	PUBLIC realtimenet::network
	PRIVATE realtime_net_network_internal realtime_net_utility_internal
)
target_precompile_headers(realtime_net_server PRIVATE ${PCH_HEADERS})

# client
realtime_net_add_layer(realtime_net_client client
	${INCLUDE_DIR}/client/Client.hpp
	${INCLUDE_DIR}/client/ClientSettings.hpp
	${SOURCE_DIR}/client/Client.cpp
	${SOURCE_DIR}/client/ClientSession.hpp
	${SOURCE_DIR}/client/ClientSession.cpp
	${SOURCE_DIR}/client/ClientSettings.cpp
	${SOURCE_DIR}/client/ClientTransport.hpp
	${SOURCE_DIR}/client/ClientTransportFactory.hpp
	${SOURCE_DIR}/client/ClientTransportFactory.cpp
	${SOURCE_DIR}/client/MainEventQueue.hpp
	${SOURCE_DIR}/client/MainEventQueue.cpp
	${SOURCE_DIR}/client/NetworkThread.hpp
	${SOURCE_DIR}/client/NetworkThread.cpp
	${SOURCE_DIR}/client/ReconnectTimer.hpp
	${SOURCE_DIR}/client/ReconnectTimer.cpp
	${SOURCE_DIR}/client/StreamClientTransport.hpp
	${SOURCE_DIR}/client/StreamClientTransport.cpp
	${SOURCE_DIR}/client/ServerConnection.hpp
	${SOURCE_DIR}/client/ServerConnection.cpp
)
add_library(realtimenet::client ALIAS realtime_net_client)
target_link_libraries(realtime_net_client
	PUBLIC realtimenet::network
	PRIVATE realtime_net_network_internal realtime_net_utility_internal
)
target_precompile_headers(realtime_net_client PRIVATE ${PCH_HEADERS})

# 예제와 서버 시나리오 테스트. 이 저장소를 직접 빌드할 때만 기본으로 켜고, add_subdirectory()로 가져가면 끔
option(REALTIME_NET_BUILD_EXAMPLES "Build the app sample (chat server, client, loadtest)" ${PROJECT_IS_TOP_LEVEL})
option(REALTIME_NET_BUILD_TESTS "Register server scenario tests (needs Python 3 and the examples)" ${PROJECT_IS_TOP_LEVEL})

if(REALTIME_NET_BUILD_EXAMPLES)
	add_subdirectory(examples/app-sample)
endif()

if(REALTIME_NET_BUILD_TESTS)
	enable_testing()
	add_subdirectory(tests)
endif()
