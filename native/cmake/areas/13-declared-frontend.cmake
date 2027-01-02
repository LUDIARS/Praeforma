#担当13: Pf の画面を MONAD の宣言で出す口と、各サービスのシーンの読み取り。定義は spec/interface/declared-frontend.md
praeforma_native_sources(
	src/pf/areas/a13_frontend/area.cpp
	src/pf/areas/a13_frontend/door.cpp
	src/pf/areas/a13_frontend/operations.cpp
	src/pf/areas/a13_frontend/repo_reader.cpp
	src/pf/areas/a13_frontend/scene_report.cpp
	src/pf/areas/a13_frontend/scenes.cpp
	src/pf/areas/a13_frontend/shapes.cpp
	src/pf/areas/a13_frontend/site.cpp
	src/pf/areas/a13_frontend/specs.cpp
	src/pf/areas/a13_frontend/talk.cpp
	src/pf/areas/a13_frontend/revisions.cpp
	src/pf/areas/a13_frontend/ux.cpp)
praeforma_native_test(declared_scenes areas/13_scenes_tests.cpp)
praeforma_native_test(declared_door areas/13_door_tests.cpp)
praeforma_native_test(revision_moves areas/13_revision_moves_tests.cpp)
