add_executable(app_sample_client
	main.cpp
	AppClientSample.hpp
	AppClientSample.cpp
	ChatState.hpp
	ChatState.cpp
)
set_target_properties(app_sample_client PROPERTIES OUTPUT_NAME client)
target_include_directories(app_sample_client PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(app_sample_client PRIVATE realtimenet::client app_sample_protocol)

# 실행 파일을 다시 링크하지 않아도 설정 파일이 바뀌면 복사되도록 빌드마다 확인함
add_custom_target(chat_client_config ALL
	COMMAND ${CMAKE_COMMAND} -E copy_if_different
		${CMAKE_CURRENT_SOURCE_DIR}/client-config.jsonc $<TARGET_FILE_DIR:app_sample_client>/client-config.jsonc
)
add_dependencies(chat_client_config app_sample_client)
