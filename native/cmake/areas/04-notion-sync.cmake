#担当04: Notion 同期 (server/src/routes/notion-sync.ts、lib/notion-*.ts)
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a04_notion_sync/area.cpp
	src/pf/areas/a04_notion_sync/js_value.cpp
	src/pf/areas/a04_notion_sync/notion_board.cpp
	src/pf/areas/a04_notion_sync/notion_content.cpp
	src/pf/areas/a04_notion_sync/notion_http.cpp
	src/pf/areas/a04_notion_sync/notion_store.cpp
	src/pf/areas/a04_notion_sync/notion_sync.cpp
	src/pf/areas/a04_notion_sync/planning_requirements.cpp)
praeforma_native_test(notion_sync areas/04_notion_sync_tests.cpp)
