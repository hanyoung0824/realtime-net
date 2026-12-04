find_package(boost_asio CONFIG REQUIRED)
find_package(Threads REQUIRED)

add_executable(app_sample_loadtest
	main.cpp
	LoadTest.hpp
	LoadTest.cpp
	Bot.hpp
	Bot.cpp
)
set_target_properties(app_sample_loadtest PROPERTIES OUTPUT_NAME loadtest)
target_include_directories(app_sample_loadtest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(app_sample_loadtest PRIVATE app_sample_protocol Boost::asio Threads::Threads)
if(WIN32)
	target_compile_definitions(app_sample_loadtest PRIVATE _WIN32_WINNT=0x0A00)
endif()

# 부하 테스트용 서버 설정. server 실행 파일에 인자로 넘김
# 실행 파일을 다시 링크하지 않아도 설정 파일이 바뀌면 복사되도록 빌드마다 확인함
add_custom_target(chat_loadtest_config ALL
	COMMAND ${CMAKE_COMMAND} -E copy_if_different
		${CMAKE_CURRENT_SOURCE_DIR}/loadtest-server-config.jsonc $<TARGET_FILE_DIR:app_sample_loadtest>/loadtest-server-config.jsonc
)
add_dependencies(chat_loadtest_config app_sample_loadtest)
