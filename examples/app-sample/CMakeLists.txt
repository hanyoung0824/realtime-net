# 엔진으로 만든 채팅 서버, 콘솔 클라이언트, 부하 테스트. tests/의 서버 시나리오 테스트도 이 실행 파일들을 씀
# 엔진을 add_subdirectory()로 가져가는 프로젝트와 겹치지 않도록 타깃 이름에 app_sample_을 붙이고 실행 파일 이름은 그대로 둠
add_subdirectory(protocol)
add_subdirectory(server)
add_subdirectory(client)
add_subdirectory(loadtest)
