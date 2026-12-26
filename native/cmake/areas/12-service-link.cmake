#担当12: ほかのサービスからの読み取りと書き込み (サービス間の接続)。定義は spec/interface/service-link.md
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a12_service_link/area.cpp
	src/pf/areas/a12_service_link/chains.cpp
	src/pf/areas/a12_service_link/link.cpp
	src/pf/areas/a12_service_link/link_config.cpp
	src/pf/areas/a12_service_link/operations.cpp)
praeforma_native_test(service_link areas/12_service_link_tests.cpp)
praeforma_native_test(service_chains areas/12_chains_tests.cpp)
foreach(name service_link service_chains)
	if(TARGET praeforma_native_test_${name})
		target_link_libraries(praeforma_native_test_${name} PRIVATE Celeritas::celeritas OpenSSL::Crypto)
	endif()
endforeach()
