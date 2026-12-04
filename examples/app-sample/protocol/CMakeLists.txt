add_library(app_sample_protocol INTERFACE
	Protocol.hpp
	ClientToServer.hpp
	ServerToClient.hpp
)
target_include_directories(app_sample_protocol INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(app_sample_protocol INTERFACE realtimenet::packet)
