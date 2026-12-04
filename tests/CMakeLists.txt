# 서버를 띄워 시나리오를 확인하는 테스트. Python이 없으면 등록하지 않음
find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND OR NOT TARGET app_sample_server)
	message(STATUS "Server tests disabled (needs Python 3 and the app_sample_server target)")
	return()
endif()

set(SERVER_TEST_SCENARIOS
	chat receive_limit heartbeat send_queue_limit
	shutdown force_shutdown login_timeout max_connections version_mismatch logout
)
set(SERVER_TEST_ARGUMENTS
	--server $<TARGET_FILE:app_sample_server>
	--base-config ${PROJECT_SOURCE_DIR}/examples/app-sample/server/server-config.jsonc
)
if(TARGET app_sample_loadtest)
	list(APPEND SERVER_TEST_SCENARIOS load)
	list(APPEND SERVER_TEST_ARGUMENTS --loadtest $<TARGET_FILE:app_sample_loadtest>)
endif()
if(TARGET app_sample_client)
	list(APPEND SERVER_TEST_SCENARIOS reconnect quit_while_connecting client_disconnect_reason)
	list(APPEND SERVER_TEST_ARGUMENTS --client $<TARGET_FILE:app_sample_client> --client-config ${PROJECT_SOURCE_DIR}/examples/app-sample/client/client-config.jsonc)
endif()

foreach(scenario IN LISTS SERVER_TEST_SCENARIOS)
	add_test(NAME server.${scenario}
		COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/server_tests.py ${SERVER_TEST_ARGUMENTS} ${scenario}
	)
	set_tests_properties(server.${scenario} PROPERTIES TIMEOUT 60)
endforeach()

# 같은 시나리오를 WebSocket으로 다시 돌림. TCP 소켓으로 직접 서버를 흉내 내는 시나리오와 TCP만 쓰는 loadtest는 뺌
set(WEBSOCKET_TEST_SCENARIOS ${SERVER_TEST_SCENARIOS})
list(REMOVE_ITEM WEBSOCKET_TEST_SCENARIOS load quit_while_connecting client_disconnect_reason)
if(TARGET app_sample_client)
	list(APPEND WEBSOCKET_TEST_SCENARIOS quit_while_handshaking)
endif()

foreach(scenario IN LISTS WEBSOCKET_TEST_SCENARIOS)
	add_test(NAME server.websocket.${scenario}
		COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/server_tests.py ${SERVER_TEST_ARGUMENTS}
			--transport websocket ${scenario}
	)
	set_tests_properties(server.websocket.${scenario} PROPERTIES TIMEOUT 60)
endforeach()
