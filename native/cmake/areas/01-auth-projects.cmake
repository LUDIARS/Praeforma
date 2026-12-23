#担当01: 複数人モードの認証 (PASETO)、projects / members の書き込み (server/src/routes/projects.ts、auth/paseto.ts)
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a01_auth_projects/area.cpp
	src/pf/areas/a01_auth_projects/paseto.cpp
	src/pf/areas/a01_auth_projects/projects.cpp)
praeforma_native_test(paseto areas/01_paseto_tests.cpp)
praeforma_native_test(a01_projects areas/01_projects_tests.cpp)
