// Domain: native-server
#include <list>

#include "check.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/wait_slots.hpp"

using namespace pf::http;

//上限まで取れて、次は 429 で断り、1 つ返すとまた取れる
template <class Slot>
static void check_limit(int limit, const std::string& code) {
	std::list<Slot> held;
	for (int i = 0; i < limit; ++i) held.emplace_back();
	for (int i = 0; i < 2; ++i) {	//断った要求は枠を減らさない
		try {
			const Slot extra;
			CHECK(false);
		} catch (const AppError& e) {
			CHECK_EQ(e.status(), 429);
			CHECK_EQ(e.error(), code);
		}
	}
	held.pop_back();
	const Slot again;
	CHECK_THROWS(Slot());
}

TEST_CASE("wait slots: LLM は 4、Anatomia は 16 まで") {
	check_limit<LlmSlot>(kLlmSlots, "llm_busy");
	check_limit<AnatomiaSlot>(kAnatomiaSlots, "anatomia_busy");
}

TEST_CASE("wait slots: LLM の枠が埋まっていても、Anatomia の枠は使える") {
	std::list<LlmSlot> held;
	for (int i = 0; i < kLlmSlots; ++i) held.emplace_back();
	const AnatomiaSlot other;
	CHECK_THROWS(LlmSlot());
}

PF_TEST_MAIN()
