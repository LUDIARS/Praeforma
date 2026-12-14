#Praeforma native の依存。取得するものは commit で固定する
#  - Lorica:  入力上限とハードニング (Lapilli native と同じ cab4f12)。Portus の find_package(Lorica CONFIG) を OVERRIDE_FIND_PACKAGE で満たす
#  - Portus:  HTTP / WebSocket サーバ (cpp/ だけを使う)
#  - Lapilli: lib/lapilli サブモジュール (Node 側と同じ commit) の cpp/sqlite (SQLite はシステムのもの) と
#             native/ の Lapilli::core (JSON.stringify / Number() と同じ挙動の JSON・数値。nlohmann_json を固定版で取得)
#  - OpenSSL 3 / SQLite3: システムのもの
#FETCHCONTENT_SOURCE_DIR_LORICA / FETCHCONTENT_SOURCE_DIR_PORTUS で手元の checkout を使える (取得しない)
include_guard(GLOBAL)
include(FetchContent)

find_package(Threads REQUIRED)
find_package(OpenSSL 3.0 REQUIRED)
find_package(SQLite3 REQUIRED)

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
FetchContent_Declare(portus
	GIT_REPOSITORY https://github.com/LUDIARS/Portus.git
	GIT_TAG a3cf04637f5d0f5cb96d41ae541ef5d468af7fae
	SOURCE_SUBDIR cpp
	#Windows 以外でのビルド失敗を直す (cmake/patch-portus-sink.cmake)。何度当てても同じ結果になる
	PATCH_COMMAND ${CMAKE_COMMAND} -P "${CMAKE_CURRENT_LIST_DIR}/patch-portus-sink.cmake" <SOURCE_DIR>/cpp/src/log/sink.cpp)
FetchContent_MakeAvailable(portus)

#--- Lapilli cpp/sqlite (サブモジュール) ---
set(PRAEFORMA_LAPILLI_DIR "${CMAKE_CURRENT_LIST_DIR}/../../lib/lapilli" CACHE PATH "Lapilli checkout (default: the lib/lapilli submodule)")
if(NOT EXISTS "${PRAEFORMA_LAPILLI_DIR}/cpp/sqlite/CMakeLists.txt")
	message(FATAL_ERROR "Praeforma native: ${PRAEFORMA_LAPILLI_DIR}/cpp/sqlite is missing; run `git submodule update --init lib/lapilli`")
endif()
set(LAPILLI_LORICA_DIR "${lorica_SOURCE_DIR}" CACHE PATH "" FORCE)
set(LAPILLI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${PRAEFORMA_LAPILLI_DIR}/cpp/sqlite" "${CMAKE_BINARY_DIR}/_deps/lapilli-sqlite-build")

#--- Lapilli native (core だけ。crypto / one_shot / net は要る段で ON にする) ---
set(LAPILLI_NATIVE_CRYPTO OFF CACHE BOOL "" FORCE)
set(LAPILLI_NATIVE_ONE_SHOT OFF CACHE BOOL "" FORCE)
set(LAPILLI_NATIVE_NET OFF CACHE BOOL "" FORCE)
set(LAPILLI_NATIVE_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${PRAEFORMA_LAPILLI_DIR}/native" "${CMAKE_BINARY_DIR}/_deps/lapilli-native-build")
