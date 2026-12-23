#担当05: 要件定義モードと UX の Anatomia の根拠 (server/src/routes/studio.ts、ux-design.ts の anatomia-evidence、lib/anatomia-graph/)
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a05_studio/area.cpp
	src/pf/areas/a05_studio/evidence.cpp
	src/pf/areas/a05_studio/graph.cpp
	src/pf/areas/a05_studio/studio.cpp
	src/pf/areas/a05_studio/suggest.cpp)
praeforma_native_test(studio areas/05_studio_tests.cpp)
if(PRAEFORMA_NATIVE_TESTS)
	#文字の種類の表を比べるとき、ICU の版 (u_charAge) を見る
	target_link_libraries(praeforma_native_test_studio PRIVATE ICU::uc)
endif()
