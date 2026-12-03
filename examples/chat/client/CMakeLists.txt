add_executable(chat_client
	main.cpp
	ChatClient.hpp
	ChatClient.cpp
	ChatState.hpp
	ChatState.cpp
)
set_target_properties(chat_client PROPERTIES OUTPUT_NAME client)
target_include_directories(chat_client PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(chat_client PRIVATE realtimenet::client chat_protocol)

# 실행 파일을 다시 링크하지 않아도 설정 파일이 바뀌면 복사되도록 빌드마다 확인함
add_custom_target(chat_client_config ALL
	COMMAND ${CMAKE_COMMAND} -E copy_if_different
		${CMAKE_CURRENT_SOURCE_DIR}/client-config.jsonc $<TARGET_FILE_DIR:chat_client>/client-config.jsonc
)
add_dependencies(chat_client_config chat_client)
