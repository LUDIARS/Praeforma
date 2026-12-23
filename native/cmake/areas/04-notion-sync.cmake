#担当04: Notion 同期 (server/src/routes/notion-sync.ts、lib/notion-*.ts)
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a04_notion_sync/area.cpp)
