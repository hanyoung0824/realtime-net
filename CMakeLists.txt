cmake_minimum_required(VERSION 3.25)
project(realtime_net LANGUAGES CXX)

find_package(boost_asio CONFIG REQUIRED)
find_package(boost_beast CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(Threads REQUIRED)

# 모듈: utility, packet ← network ← server, client
# 모듈마다 폴더 하나에 공개 범위별로 세 칸을 둠
#   include/realtimenet/<모듈>/            응용에 공개. 타깃 realtimenet::<모듈>을 링크하면 보임
#   internal/realtimenet/<모듈>/           엔진의 다른 모듈에만 공개. realtime_net_<모듈>_internal을 링크해야 보임
#   src/                                   이 모듈 안에서만. 같은 폴더의 .cpp만 include
# include는 src/ 안의 헤더를 빼고 항상 "realtimenet/<모듈>/..." 전체 경로로 씀
# 응용은 protocol이 realtimenet::packet, 서버가 realtimenet::server, 클라이언트가 realtimenet::client만 링크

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

# 모듈 폴더의 include/, internal/, src/를 타깃에 연결함
# realtime_net_<모듈>과 별칭 realtimenet::<모듈>을 만들고, internal/이 있으면 realtime_net_<모듈>_internal도 만듦
# 모듈 폴더는 기본이 <모듈>/이고, DIR로 바꿀 수 있음 (client는 client/cpp/)
function(realtime_net_add_module module)
	cmake_parse_arguments(PARSE_ARGV 1 arg "" "DIR" "")
	set(target realtime_net_${module})

	if(arg_DIR)
		set(dir ${CMAKE_CURRENT_SOURCE_DIR}/${arg_DIR})
	else()
		set(dir ${CMAKE_CURRENT_SOURCE_DIR}/${module})
	endif()

	add_library(${target} STATIC ${arg_UNPARSED_ARGUMENTS})
	add_library(realtimenet::${module} ALIAS ${target})
	target_include_directories(${target} PUBLIC ${dir}/include)
	target_compile_features(${target} PUBLIC cxx_std_20)
	# 공개 헤더에도 한글 주석이 있으므로 헤더를 include하는 쪽까지 UTF-8로 읽게 함
	if(MSVC)
		target_compile_options(${target} PUBLIC /utf-8)
	endif()

	if(EXISTS ${dir}/internal)
		add_library(${target}_internal INTERFACE)
		target_include_directories(${target}_internal INTERFACE ${dir}/internal)
		target_link_libraries(${target} PRIVATE ${target}_internal)
	endif()
endfunction()

# utility
realtime_net_add_module(utility
	${CMAKE_CURRENT_SOURCE_DIR}/utility/include/realtimenet/utility/ConfigPath.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/include/realtimenet/utility/JsonConfig.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/include/realtimenet/utility/Log.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/include/realtimenet/utility/LogSettings.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/include/realtimenet/utility/TokenBucket.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/internal/realtimenet/utility/EngineLog.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/internal/realtimenet/utility/Logger.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/internal/realtimenet/utility/SettingsReader.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/src/ConfigPath.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/src/JsonConfig.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/src/LogSettings.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/src/Logger.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/src/SettingsReader.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/utility/src/TokenBucket.cpp
)
# spdlog는 로거 구현에만 쓰고 공개 헤더에는 드러내지 않음
target_link_libraries(realtime_net_utility
	PUBLIC nlohmann_json::nlohmann_json Threads::Threads
	PRIVATE spdlog::spdlog
)

# packet (응용 protocol이 연결 등을 몰라도 되도록 network와 별도 모듈)
realtime_net_add_module(packet
	${CMAKE_CURRENT_SOURCE_DIR}/packet/include/realtimenet/packet/Packet.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/packet/include/realtimenet/packet/PacketReader.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/packet/include/realtimenet/packet/PacketWriter.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/packet/src/Packet.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/packet/src/PacketReader.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/packet/src/PacketWriter.cpp
)

# network
realtime_net_add_module(network
	${CMAKE_CURRENT_SOURCE_DIR}/network/include/realtimenet/network/Connection.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/include/realtimenet/network/DisconnectReason.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/include/realtimenet/network/HeartbeatSettings.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/include/realtimenet/network/PacketDispatcher.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/include/realtimenet/network/TransportType.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/internal/realtimenet/network/ConnectionEvents.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/internal/realtimenet/network/ConnectionOptions.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/internal/realtimenet/network/ControlPackets.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/internal/realtimenet/network/Heartbeat.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/internal/realtimenet/network/NetworkStats.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/internal/realtimenet/network/PacketHeader.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/internal/realtimenet/network/PacketRouter.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/internal/realtimenet/network/PrivateAddress.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/internal/realtimenet/network/StreamConnection.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/internal/realtimenet/network/TcpStream.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/internal/realtimenet/network/WebSocketStream.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/src/ControlPackets.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/src/Heartbeat.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/src/PacketRouter.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/network/src/StreamConnection.cpp
)
target_link_libraries(realtime_net_network
	PUBLIC realtimenet::packet realtimenet::utility Boost::asio Boost::beast Threads::Threads
)
# network 내부 헤더는 utility 내부 헤더(EngineLog 등)를 씀
target_link_libraries(realtime_net_network_internal INTERFACE realtime_net_utility_internal)
if(WIN32)
	target_compile_definitions(realtime_net_network PUBLIC _WIN32_WINNT=0x0A00)
endif()
target_precompile_headers(realtime_net_network PRIVATE ${PCH_HEADERS})

# server
realtime_net_add_module(server
	${CMAKE_CURRENT_SOURCE_DIR}/server/include/realtimenet/server/Server.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/include/realtimenet/server/ServerSettings.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/include/realtimenet/server/Session.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/ConnectionManager.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/ConnectionManager.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/ConnectionRegistry.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/ConnectionRegistry.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/GuardedTask.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/Listener.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/Listener.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/Server.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/RepeatingTimer.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/RepeatingTimer.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/ServerMonitor.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/ServerMonitor.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/ServerSettings.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/ServerTransport.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/ServerTransportFactory.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/ServerTransportFactory.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/SessionManager.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/SessionManager.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/ShutdownSignalHandler.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/ShutdownSignalHandler.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/StreamServerTransport.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/server/src/StreamServerTransport.hpp
)
target_link_libraries(realtime_net_server
	PUBLIC realtimenet::network
	PRIVATE realtime_net_network_internal realtime_net_utility_internal
)
target_precompile_headers(realtime_net_server PRIVATE ${PCH_HEADERS})

# client
realtime_net_add_module(client DIR client/cpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/include/realtimenet/client/Client.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/include/realtimenet/client/ClientSettings.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/Client.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/ClientSession.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/ClientSession.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/ClientSettings.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/ClientTransport.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/ClientTransportFactory.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/ClientTransportFactory.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/MainEventQueue.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/MainEventQueue.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/NetworkThread.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/NetworkThread.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/ReconnectTimer.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/ReconnectTimer.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/ServerConnection.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/ServerConnection.hpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/StreamClientTransport.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/client/cpp/src/StreamClientTransport.hpp
)
target_link_libraries(realtime_net_client
	PUBLIC realtimenet::network
	PRIVATE realtime_net_network_internal realtime_net_utility_internal
)
target_precompile_headers(realtime_net_client PRIVATE ${PCH_HEADERS})

# 서버 시나리오 테스트(테스트용 채팅 서버, 클라이언트 포함). 이 저장소를 직접 빌드할 때만 기본으로 켜고, add_subdirectory()로 가져가면 끔
option(REALTIME_NET_BUILD_TESTS "Build the test chat app and register server scenario tests (needs Python 3)" ${PROJECT_IS_TOP_LEVEL})

if(REALTIME_NET_BUILD_TESTS)
	enable_testing()
	add_subdirectory(tests/app)
	add_subdirectory(tests)
endif()
