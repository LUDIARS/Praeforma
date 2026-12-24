// Domain: native-server
#pragma once
//最小のテスト枠。TEST_CASE で登録し、CHECK / CHECK_EQ は失敗を数えて続ける
#include <cstdio>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

//期待値の置き場所。ビルドでは CMake が絶対パスを渡す。Revisor の Praesidium は文字列の define を渡せないので、そのときの既定値
#ifndef PF_TEST_FIXTURES
#define PF_TEST_FIXTURES "native/tests/fixtures"
#endif

namespace pf_test {

struct Case {
	const char* name;
	std::function<void()> fn;
};

inline std::vector<Case>& cases() {
	static std::vector<Case> all;
	return all;
}

inline int& failures() {
	static int count = 0;
	return count;
}

struct Register {
	Register(const char* name, std::function<void()> fn) { cases().push_back({ name, std::move(fn) }); }
};

template <class A, class B>
void check_eq(const A& a, const B& b, const char* expr, const char* file, int line) {
	if (a == b) return;
	std::ostringstream msg;
	msg << a << " != " << b;
	std::fprintf(stderr, "%s:%d: CHECK_EQ(%s) failed: %s\n", file, line, expr, msg.str().c_str());
	++failures();
}

}

#define PF_CAT2(a, b) a##b
#define PF_CAT(a, b) PF_CAT2(a, b)
#define TEST_CASE(name) \
	static void PF_CAT(pf_test_fn_, __LINE__)(); \
	static pf_test::Register PF_CAT(pf_test_reg_, __LINE__)(name, PF_CAT(pf_test_fn_, __LINE__)); \
	static void PF_CAT(pf_test_fn_, __LINE__)()
#define CHECK(cond) \
	do { \
		if (!(cond)) { \
			std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
			++pf_test::failures(); \
		} \
	} while (0)
#define CHECK_EQ(a, b) pf_test::check_eq((a), (b), #a ", " #b, __FILE__, __LINE__)
#define CHECK_THROWS(expr) \
	do { \
		bool pf_thrown = false; \
		try { (void)(expr); } catch (...) { pf_thrown = true; } \
		if (!pf_thrown) { \
			std::fprintf(stderr, "%s:%d: CHECK_THROWS(%s) did not throw\n", __FILE__, __LINE__, #expr); \
			++pf_test::failures(); \
		} \
	} while (0)

#define PF_TEST_MAIN() \
	int main() { \
		for (const auto& c : pf_test::cases()) { \
			const int before = pf_test::failures(); \
			try { c.fn(); } catch (const std::exception& e) { \
				std::fprintf(stderr, "%s: unexpected exception: %s\n", c.name, e.what()); \
				++pf_test::failures(); \
			} \
			std::printf("%s %s\n", pf_test::failures() == before ? "ok  " : "FAIL", c.name); \
		} \
		return pf_test::failures() == 0 ? 0 : 1; \
	}
