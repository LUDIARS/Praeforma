#担当06: 会話とドメイン候補 (server/src/routes/conversations.ts、domain-proposals.ts)
#  ソースはここに足す (native/CMakeLists.txt は触らない)。テストは praeforma_native_test(<名前> <ファイル>)
praeforma_native_sources(
	src/pf/areas/a06_conversations/apply.cpp
	src/pf/areas/a06_conversations/area.cpp
	src/pf/areas/a06_conversations/conversations.cpp
	src/pf/areas/a06_conversations/domain_proposals.cpp
	src/pf/areas/a06_conversations/js_value.cpp
	src/pf/areas/a06_conversations/prompt.cpp)
praeforma_native_test(conversations areas/06_conversations_tests.cpp)
