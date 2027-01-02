// Domain: screen-flow
#pragma once
// 会話の読取スナップショットから画面用の値だけを作る。DB・時計・通信には触れない。
#include "lapilli/json.hpp"

namespace pf::conversations {
using lapilli::Json;

// 画面の会話・提案の契約。入力は読取済みの会話と画面モデル、出力は表示に必要な値だけ。
Json talk_overview(const Json& conversation);
bool proposal_labels_needed(const Json& conversation);
Json talk_proposals(const Json& conversation, const Json& model);
}
