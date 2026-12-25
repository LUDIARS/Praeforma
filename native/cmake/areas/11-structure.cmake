#担当11: 体系の組み立て (spec.structure.compose) の段。今の口は routes/fragment_core.cpp が呼ぶ
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a11_structure/compose.cpp
	src/pf/areas/a11_structure/stages.cpp)
praeforma_native_test(structure areas/11_structure_tests.cpp)
praeforma_native_test(compose areas/11_compose_tests.cpp)
