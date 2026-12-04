add_executable(app_sample_server
	main.cpp
	AppServerSample.hpp
	AppServerSample.cpp
	User.hpp
	User.cpp
	UserManager.hpp
	UserManager.cpp
)
set_target_properties(app_sample_server PROPERTIES OUTPUT_NAME server)
target_include_directories(app_sample_server PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(app_sample_server PRIVATE realtimenet::server app_sample_protocol)

# 실행 파일을 다시 링크하지 않아도 설정 파일이 바뀌면 복사되도록 빌드마다 확인함
add_custom_target(chat_server_config ALL
	COMMAND ${CMAKE_COMMAND} -E copy_if_different
		${CMAKE_CURRENT_SOURCE_DIR}/server-config.jsonc $<TARGET_FILE_DIR:app_sample_server>/server-config.jsonc
)
add_dependencies(chat_server_config app_sample_server)
