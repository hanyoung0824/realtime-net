add_executable(chat_server
	main.cpp
	ChatServer.hpp
	ChatServerSettings.hpp
	ChatServerSettings.cpp
	ChatServer.cpp
	User.hpp
	User.cpp
	UserManager.hpp
	UserManager.cpp
)
set_target_properties(chat_server PROPERTIES OUTPUT_NAME server)
target_include_directories(chat_server PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chat_server PRIVATE realtimenet::server chat_protocol)

# 실행 파일을 다시 링크하지 않아도 설정 파일이 바뀌면 복사되도록 빌드마다 확인함
add_custom_target(chat_server_config ALL
	COMMAND ${CMAKE_COMMAND} -E copy_if_different
		${CMAKE_CURRENT_SOURCE_DIR}/server-config.jsonc $<TARGET_FILE_DIR:chat_server>/server-config.jsonc
)
add_dependencies(chat_server_config chat_server)
