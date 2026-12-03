add_library(chat_protocol INTERFACE
	Protocol.hpp
	ClientToServer.hpp
	ServerToClient.hpp
)
target_include_directories(chat_protocol INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chat_protocol INTERFACE realtimenet::packet)
