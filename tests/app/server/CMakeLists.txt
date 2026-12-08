add_executable(test_app_server
	main.cpp
	AppServerSample.hpp
	AppServerSample.cpp
	User.hpp
	User.cpp
	UserManager.hpp
	UserManager.cpp
)
set_target_properties(test_app_server PROPERTIES OUTPUT_NAME server)
target_include_directories(test_app_server PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_app_server PRIVATE realtimenet::server test_app_protocol)

# 실행 파일을 다시 링크하지 않아도 설정 파일이 바뀌면 복사되도록 빌드마다 확인함
add_custom_target(test_app_server_config ALL
	COMMAND ${CMAKE_COMMAND} -E copy_if_different
		${CMAKE_CURRENT_SOURCE_DIR}/server-config.jsonc $<TARGET_FILE_DIR:test_app_server>/server-config.jsonc
)
add_dependencies(test_app_server_config test_app_server)
