#Praeforma native の依存。取得するものは commit で固定する
#  - Lorica:  入力上限とハードニング (Lapilli native と同じ cab4f12)。Portus の find_package(Lorica CONFIG) を OVERRIDE_FIND_PACKAGE で満たす
#  - Portus:  HTTP / WebSocket サーバ (cpp/ だけを使う)
#  - Lapilli: lib/lapilli サブモジュール (Node 側と同じ commit) の native/ の Lapilli::core
#             (JSON.stringify / Number() と同じ挙動の JSON・数値。nlohmann_json を固定版で取得)
#  - OpenSSL 3 / libpq (PostgreSQL のクライアント) / ICU (照合): システムのもの
#FETCHCONTENT_SOURCE_DIR_LORICA / FETCHCONTENT_SOURCE_DIR_PORTUS で手元の checkout を使える (取得しない)
include_guard(GLOBAL)
include(FetchContent)

find_package(Threads REQUIRED)
find_package(OpenSSL 3.0 REQUIRED)
find_package(PostgreSQL REQUIRED)
find_package(ICU REQUIRED COMPONENTS i18n uc)

#--- Lorica ---
set(LORICA_BUILD_PROTECTION OFF CACHE BOOL "" FORCE)
set(LORICA_BUILD_CONTRACTS OFF CACHE BOOL "" FORCE)
set(LORICA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(lorica
	GIT_REPOSITORY https://github.com/LUDIARS/Lorica.git
	GIT_TAG cab4f12086e30484f249d1b4aa479bf7cdec13a9
	OVERRIDE_FIND_PACKAGE)
FetchContent_MakeAvailable(lorica)
if(NOT COMMAND lorica_harden_target)
	message(FATAL_ERROR "Praeforma native: Lorica did not define lorica_harden_target()")
endif()

#--- Portus (cpp/) ---
set(PORTUS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PORTUS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
#DB は自前の src/pf/db/ (libpq) を使う。portus::postgres は新しい Lorica が要るので作らない
set(PORTUS_WITH_POSTGRES OFF CACHE STRING "" FORCE)
FetchContent_Declare(portus
	GIT_REPOSITORY https://github.com/LUDIARS/Portus.git
	#main (PR #9。残り全部のルート {name:*}・strict_paths・PASETO の検証と鍵の定期取得を含む)
	GIT_TAG 19a7c0296f0438aa464f672c4009bf8b78fa5049
	SOURCE_SUBDIR cpp)
FetchContent_MakeAvailable(portus)

#--- Lapilli (サブモジュール) ---
set(PRAEFORMA_LAPILLI_DIR "${CMAKE_CURRENT_LIST_DIR}/../../lib/lapilli" CACHE PATH "Lapilli checkout (default: the lib/lapilli submodule)")
if(NOT EXISTS "${PRAEFORMA_LAPILLI_DIR}/native/CMakeLists.txt")
	message(FATAL_ERROR "Praeforma native: ${PRAEFORMA_LAPILLI_DIR}/native is missing; run `git submodule update --init lib/lapilli`")
endif()
set(LAPILLI_LORICA_DIR "${lorica_SOURCE_DIR}" CACHE PATH "" FORCE)
set(LAPILLI_BUILD_TESTS OFF CACHE BOOL "" FORCE)

#--- Lapilli native (core と one_shot。crypto / net は要る段で ON にする) ---
set(LAPILLI_NATIVE_CRYPTO OFF CACHE BOOL "" FORCE)
set(LAPILLI_NATIVE_ONE_SHOT ON CACHE BOOL "" FORCE)
set(LAPILLI_NATIVE_NET OFF CACHE BOOL "" FORCE)
set(LAPILLI_NATIVE_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${PRAEFORMA_LAPILLI_DIR}/native" "${CMAKE_BINARY_DIR}/_deps/lapilli-native-build")
