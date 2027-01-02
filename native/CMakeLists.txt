#Praeforma native (C++): Node 版 server/ の C++ 移植。計画は spec/plan/native-migration.md
#
#  praeforma_native_core   設定・ローカルアクセス判定・版・DB 状態・HTTP の組み立て (静的ライブラリ)
#  praeforma-native        実行ファイル (個人用モード、保存先は Postgres)
#  praeforma_native_test_* ctest
cmake_minimum_required(VERSION 3.24)
project(PraeformaNative VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(PRAEFORMA_NATIVE_TESTS "Build the Praeforma native tests" ON)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PraeformaNativeDependencies.cmake")

function(praeforma_configure_target target)
	target_compile_features(${target} PUBLIC cxx_std_23)
	#lorica_contracts を、実行ファイルの隣から読む (フォルダごと移しても動く)
	set_target_properties(${target} PROPERTIES BUILD_RPATH "$ORIGIN" BUILD_RPATH_USE_ORIGIN ON)
	if(MSVC)
		target_compile_options(${target} PRIVATE /utf-8 /W4 /permissive-)
		target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
	else()
		target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
	endif()
	lorica_harden_target(${target})
endfunction()

add_library(praeforma_native_core STATIC
	src/pf/config.cpp
	src/pf/local_access.cpp
	src/pf/origin.cpp
	src/pf/repo_root.cpp
	src/pf/service_version.cpp
	src/pf/anatomia/client.cpp
	src/pf/areas/areas.cpp
	src/pf/chain/ledger.cpp
	src/pf/cli/cli.cpp
	src/pf/cli/db_init.cpp
	src/pf/cli/migrate.cpp
	src/pf/cli/snapshot.cpp
	src/pf/auth/identity.cpp
	src/pf/events/audit_actions.cpp
	src/pf/events/management.cpp
	src/pf/events/material.cpp
	src/pf/net/outbound.cpp
	src/pf/net/service_calls.cpp
	src/pf/net/whatwg_url.cpp
	src/pf/runtime/runtime.cpp
	src/pf/db/monitor.cpp
	src/pf/db/pg.cpp
	src/pf/db/rows.cpp
	src/pf/db/schema.cpp
	src/pf/git/activity.cpp
	src/pf/http/api.cpp
	src/pf/http/app.cpp
	src/pf/http/hono_query.cpp
	src/pf/http/middleware.cpp
	src/pf/http/responses.cpp
	src/pf/http/static_web.cpp
	src/pf/http/wait_slots.cpp
	src/pf/json/js_parse.cpp
	src/pf/json/v8_json_error.cpp
	src/pf/live_review/images.cpp
	src/pf/live_review/layout.cpp
	src/pf/live_review/schema.cpp
	src/pf/live_review/status.cpp
	src/pf/live_review/text.cpp
	src/pf/routes/data_design.cpp
	src/pf/routes/design_core.cpp
	src/pf/routes/domain_definitions.cpp
	src/pf/routes/generation.cpp
	src/pf/routes/layout_analysis.cpp
	src/pf/routes/manuals.cpp
	src/pf/routes/acceptance.cpp
	src/pf/routes/acceptance_summary.cpp
	src/pf/routes/domain_schemas.cpp
	src/pf/routes/layout_schemas.cpp
	src/pf/routes/object_schemas.cpp
	src/pf/routes/spec_schemas.cpp
	src/pf/routes/transition_schemas.cpp
	src/pf/routes/fragment_core.cpp
	src/pf/routes/scene_map.cpp
	src/pf/routes/export.cpp
	src/pf/routes/definition_todos.cpp
	src/pf/routes/scene_editor.cpp
	src/pf/routes/review_overlay.cpp
	src/pf/routes/review_tela.cpp
	src/pf/routes/review_actio.cpp
	src/pf/routes/revision_task_apply.cpp
	src/pf/routes/revision_task_store.cpp
	src/pf/routes/revision_task_submit.cpp
	src/pf/routes/revision_tasks.cpp
	src/pf/routes/planning_requirements.cpp
	src/pf/routes/read_core.cpp
	src/pf/routes/route_util.cpp
	src/pf/routes/ux_design.cpp
	src/pf/routes/write_core.cpp
	src/pf/text/code_points.cpp
	src/pf/text/collate.cpp
	src/pf/text/js_lower.cpp
	src/pf/text/js_nfkc.cpp
	src/pf/text/js_space.cpp
	src/pf/text/spec_terms.cpp
	src/pf/zod/zod.cpp)
if(WIN32)
	target_sources(praeforma_native_core PRIVATE src/pf/cli/platform_win.cpp)
else()
	target_sources(praeforma_native_core PRIVATE src/pf/cli/platform_posix.cpp)
endif()
target_include_directories(praeforma_native_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(praeforma_native_core PUBLIC portus::portus Lapilli::core PRIVATE Lapilli::one_shot Celeritas::celeritas Lorica::boundary PostgreSQL::PostgreSQL OpenSSL::Crypto ICU::i18n ICU::uc)
if(WIN32)
	#Windows 版 PostgreSQL の include には別の版の ICU のヘッダが入っている。リンクする ICU のものを先に見せる
	target_include_directories(praeforma_native_core BEFORE PRIVATE ${ICU_INCLUDE_DIRS})
endif()
praeforma_configure_target(praeforma_native_core)

add_executable(praeforma-native src/main.cpp)
target_link_libraries(praeforma-native PRIVATE praeforma_native_core)
praeforma_configure_target(praeforma-native)

#--- テストと、担当ごとの範囲 (cmake/areas/NN-*.cmake) ---
if(PRAEFORMA_NATIVE_TESTS)
	enable_testing()
endif()

#praeforma_native_test(<名前> <tests/ からの相対パス>)
function(praeforma_native_test name source)
	if(NOT PRAEFORMA_NATIVE_TESTS)
		return()
	endif()
	add_executable(praeforma_native_test_${name} "${CMAKE_CURRENT_SOURCE_DIR}/tests/${source}")
	target_include_directories(praeforma_native_test_${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
	target_link_libraries(praeforma_native_test_${name} PRIVATE praeforma_native_core)
	target_compile_definitions(praeforma_native_test_${name} PRIVATE PF_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
	praeforma_configure_target(praeforma_native_test_${name})
	add_test(NAME praeforma_native_${name} COMMAND praeforma_native_test_${name})
endfunction()

#praeforma_native_sources(<native/ からの相対パス>...)
function(praeforma_native_sources)
	foreach(source IN LISTS ARGN)
		target_sources(praeforma_native_core PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/${source}")
	endforeach()
endfunction()

foreach(name local_access config service_version db_rows text git input app live_review foundation cli acceptance_summary v8_json_error wait_slots chain_ledger)
	praeforma_native_test(${name} ${name}_tests.cpp)
endforeach()

foreach(area 01-auth-projects 02-collab 03-concept-sheets 04-notion-sync 05-studio 06-conversations 07-anatomia 08-management 09-references 10-acceptance-events 11-structure 12-service-link 13-declared-frontend)
	include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/areas/${area}.cmake")
endforeach()
