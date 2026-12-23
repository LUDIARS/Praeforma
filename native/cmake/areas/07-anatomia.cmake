#担当07: Anatomia 突合・ドメイン定義の保存・Unity のシーン要件 (server/src/routes/anatomia.ts、domain-definitions.ts、unity-scene-specs.ts)
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a07_anatomia/anatomia_routes.cpp
	src/pf/areas/a07_anatomia/area.cpp
	src/pf/areas/a07_anatomia/domain_definition_save.cpp
	src/pf/areas/a07_anatomia/planning_requirements.cpp
	src/pf/areas/a07_anatomia/scenes.cpp
	src/pf/areas/a07_anatomia/unity_scene_specs.cpp)
praeforma_native_test(anatomia_area areas/07_anatomia_tests.cpp)
