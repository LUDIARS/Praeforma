#担当10: 受け入れの event・評価・終了とブランチの写し (server/src/routes/acceptance.ts、branch-snapshot.ts)
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a10_acceptance_events/acceptance_events.cpp
	src/pf/areas/a10_acceptance_events/area.cpp
	src/pf/areas/a10_acceptance_events/branch_snapshot.cpp
	src/pf/areas/a10_acceptance_events/event_buffer.cpp
	src/pf/areas/a10_acceptance_events/snapshot_files.cpp
	src/pf/areas/a10_acceptance_events/snapshot_git.cpp
	src/pf/areas/a10_acceptance_events/v8_json_error.cpp)
praeforma_native_test(v8_json_error areas/10_v8_json_error_tests.cpp)
praeforma_native_test(acceptance_events areas/10_acceptance_events_tests.cpp)
