add_library(test_app_protocol INTERFACE
	Protocol.hpp
	ClientToServer.hpp
	ServerToClient.hpp
)
target_include_directories(test_app_protocol INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_app_protocol INTERFACE realtimenet::packet)
