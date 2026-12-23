#担当09: 参照資料・フィードバック・アセット (server/src/routes/references.ts、reference-content.ts、feedback.ts、assets.ts)
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a09_references/area.cpp
	src/pf/areas/a09_references/assets.cpp
	src/pf/areas/a09_references/feedback.cpp
	src/pf/areas/a09_references/reference_content.cpp
	src/pf/areas/a09_references/references.cpp
	src/pf/areas/a09_references/rows.cpp
	src/pf/areas/a09_references/whatwg_url.cpp)
praeforma_native_test(references areas/09_references_tests.cpp)
