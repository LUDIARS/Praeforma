#担当02: WebSocket /ws/edit (server/src/ws/collab.ts)
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a02_collab/area.cpp
	src/pf/areas/a02_collab/collab.cpp
	src/pf/areas/a02_collab/message.cpp)
praeforma_native_test(collab areas/02_collab_tests.cpp)
