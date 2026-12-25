// Domain: native-server
#pragma once
//外を待つ仕事の枠。サービス全体で数え、超えたら待たせずに 429 で断る。
//作業スレッド (48 本) が待ちだけで埋まらないようにして、死活確認とふつうの読み書きが答えられるようにする。

namespace pf::http {

enum class WaitKind { llm, anatomia };

//持っている間だけ枠を 1 つ使う。空きが無ければ AppError 429 (llm_busy、anatomia_busy)
//Thread-safety: thread-safe (数は atomic。1 つの WaitSlot は作ったスレッドだけで使う)
template <WaitKind Kind>
class WaitSlot {
public:
	WaitSlot();
	~WaitSlot();
	WaitSlot(const WaitSlot&) = delete;
	WaitSlot& operator=(const WaitSlot&) = delete;
};

//claude の子プロセス。作り直しを含めて、1 つの要求が 1 つ使う
using LlmSlot = WaitSlot<WaitKind::llm>;
//Anatomia への要求 1 回
using AnatomiaSlot = WaitSlot<WaitKind::anatomia>;

inline constexpr int kLlmSlots = 4;
inline constexpr int kAnatomiaSlots = 16;

}
