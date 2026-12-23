#担当03: 企画概要書 (server/src/routes/concept-sheets.ts、lib/concept-sheet-*.ts、lib/astra-cli.ts)
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a03_concept_sheets/area.cpp
	src/pf/areas/a03_concept_sheets/astra.cpp
	src/pf/areas/a03_concept_sheets/auto_update.cpp
	src/pf/areas/a03_concept_sheets/candidates.cpp
	src/pf/areas/a03_concept_sheets/generation.cpp
	src/pf/areas/a03_concept_sheets/jobs.cpp
	src/pf/areas/a03_concept_sheets/material.cpp
	src/pf/areas/a03_concept_sheets/sheet_html.cpp
	src/pf/areas/a03_concept_sheets/store.cpp
	src/pf/areas/a03_concept_sheets/writer.cpp)
praeforma_native_test(concept_sheets areas/03_concept_sheets_tests.cpp)
