# 서버를 띄워 시나리오를 확인하는 테스트. Python이 없으면 등록하지 않음
find_package(Python3 COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND OR NOT TARGET test_app_server)
	message(STATUS "Server tests disabled (needs Python 3 and the test_app_server target)")
	return()
endif()

set(SERVER_TEST_SCENARIOS
	chat receive_limit heartbeat send_queue_limit
	shutdown force_shutdown login_timeout max_connections task_exception version_mismatch logout
	reconnect quit_while_connecting client_disconnect_reason
)
set(SERVER_TEST_ARGUMENTS
	--server $<TARGET_FILE:test_app_server>
	--base-config ${CMAKE_CURRENT_SOURCE_DIR}/app/server/server-config.jsonc
	--client $<TARGET_FILE:test_app_client>
	--client-config ${CMAKE_CURRENT_SOURCE_DIR}/app/client/client-config.jsonc
)

foreach(scenario IN LISTS SERVER_TEST_SCENARIOS)
	add_test(NAME server.${scenario}
		COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/server_tests.py ${SERVER_TEST_ARGUMENTS} ${scenario}
	)
	set_tests_properties(server.${scenario} PROPERTIES TIMEOUT 60)
endforeach()

# 같은 시나리오를 WebSocket으로 다시 돌림. TCP 소켓으로 직접 서버를 흉내 내는 시나리오는 뺌
set(WEBSOCKET_TEST_SCENARIOS ${SERVER_TEST_SCENARIOS})
list(REMOVE_ITEM WEBSOCKET_TEST_SCENARIOS quit_while_connecting client_disconnect_reason)
list(APPEND WEBSOCKET_TEST_SCENARIOS quit_while_handshaking real_ip pending_handshakes)

foreach(scenario IN LISTS WEBSOCKET_TEST_SCENARIOS)
	add_test(NAME server.websocket.${scenario}
		COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/server_tests.py ${SERVER_TEST_ARGUMENTS}
			--transport websocket ${scenario}
	)
	set_tests_properties(server.websocket.${scenario} PROPERTIES TIMEOUT 60)
endforeach()
