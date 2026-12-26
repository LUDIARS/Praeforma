#担当08: Cc 連携・管理イベント・最近の出来事 (server/src/routes/cc.ts、project-events.ts、lib/management-*.ts)
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a08_management/area.cpp
	src/pf/areas/a08_management/cc_client.cpp
	src/pf/areas/a08_management/cc_delegation.cpp
	src/pf/areas/a08_management/cc_routes.cpp
	src/pf/areas/a08_management/cc_submissions.cpp
	src/pf/areas/a08_management/management_event.cpp
	src/pf/areas/a08_management/management_queue.cpp
	src/pf/areas/a08_management/project_events.cpp
	src/pf/areas/a08_management/spec_slice.cpp)
praeforma_native_test(management areas/08_management_tests.cpp)
praeforma_native_test(delegation areas/08_delegation_tests.cpp)
