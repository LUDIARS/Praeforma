// Domain: screen-flow
#pragma once
//Anatomia の解析シーンをシーンの登録候補にする (lib/anatomia-scenes.ts)
#include <map>
#include <string>

#include "lapilli/json.hpp"

namespace pf::areas::a07 {

//suggestLayoutKind: 'ui-2d' / 'world-2d' / 'world-3d'
std::string suggest_layout_kind(const std::string& kind, const std::string& origin);

//toSceneProposals: { stale, stale_reasons, proposals }。registered は anatomia_scene_id → layout id
lapilli::Json to_scene_proposals(const lapilli::Json& payload, const std::map<std::string, std::string>& registered);

//fetchAnatomiaScenes (token は送らない)。未設定・到達不能・未登録・形の違いを別の AppError にする
lapilli::Json fetch_scenes(const std::string& repo, int timeout_ms = 15000);

}
