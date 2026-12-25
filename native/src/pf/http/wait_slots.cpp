// Domain: native-server
#include "pf/http/wait_slots.hpp"

#include <atomic>

#include "pf/http/app_error.hpp"

namespace pf::http {

namespace {

//constinit の atomic なので、作る順番と壊す順番の問題は無い
template <WaitKind Kind>
constinit std::atomic<int> used{ 0 };

template <WaitKind Kind>
constexpr int limit = Kind == WaitKind::llm ? kLlmSlots : kAnatomiaSlots;

template <WaitKind Kind>
constexpr const char* busy = Kind == WaitKind::llm ? "llm_busy" : "anatomia_busy";

}

template <WaitKind Kind>
WaitSlot<Kind>::WaitSlot() {
	if (used<Kind>.fetch_add(1) < limit<Kind>) return;
	used<Kind>.fetch_sub(1);
	throw AppError(busy<Kind>, 429);
}

template <WaitKind Kind>
WaitSlot<Kind>::~WaitSlot() {
	used<Kind>.fetch_sub(1);
}

template class WaitSlot<WaitKind::llm>;
template class WaitSlot<WaitKind::anatomia>;

}
