// Domain: scene-editing
#pragma once
#include "pf/db/pg.hpp"
#include "lapilli/json.hpp"
#include <string>
#include <vector>
#include "pf/http/app.hpp"
#include "pf/zod/zod.hpp"
#include "portus/http.hpp"

namespace pf::routes {
lapilli::Json seed_scene(db::Connection&, const std::string& pid, const std::string& lid, const std::string& name);
lapilli::Json scene_document(db::Connection&, const std::string& pid, const std::string& lid, const std::string& name);
//仕様が求める部品 (GET …/scene-editor/required-parts): { id, label, shape, spec } の配列
lapilli::Json load_required_parts(db::Connection& db, const std::string& pid, const std::string& lid);
std::vector<portus::RouteDef> scene_editor_routes(const http::AppContext& app);

//shared/scene-editor.ts の sceneSaveSchema (シーンの保存と同じ検査。ライブレビューの「シーンに反映」も使う)
const zod::Schema& scene_save_schema();
//z.string().datetime({ offset: true }) (zod 3.25)
bool zod_datetime_offset(const std::string& s);
//persistScene / persistSceneStatement: 保存の compare-and-swap (PF-SCENE-5/6)。revision が合わない・場面か project が消えていれば false。
//  呼び出し側のトランザクションの中でも使える
bool persist_scene(db::Connection& db, const std::string& lid, const std::string& pid, const lapilli::Json& document, double expected,
	const std::string& now);
//lib/scene-layer-references.ts の assertSceneLayerReferences: 自分自身は 400 scene_layer_self_reference、
//同じ project に無い (削除済みは数える) シーンは 400 unknown_scene_layer_layout
void assert_scene_layer_references(db::Connection& db, const std::string& pid, const std::string& lid, const lapilli::Json& layers);
}
