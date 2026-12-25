// Domain: spec-authoring
#pragma once
//体系の組み立て (spec.structure.compose) の段。一つの段が一つの関数で、接続を借りて結果を返す
//  仕様の確認 → 断片 → 体系の案 → シーンの地図 → シーンの詳細
//  今の口 (POST …/spec-versions/reconstructions) は、断片と案の段を順に呼ぶ。結果の形は spec/interface/spec-structure.md
#include <atomic>
#include <string>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"
#include "pf/http/app.hpp"

namespace pf::structure {

//資料の大きさの上限 (LLM に渡す JSON の UTF-16 の長さ)
inline constexpr std::size_t kMaterialLength = 180'000;
inline constexpr std::size_t kMaterialItems = 500;

//断片が無ければ 400 no_pending_fragments、ドメインが無ければ 400 domain_required
void require_fragments(const lapilli::Json& material);
void require_domains(const lapilli::Json& material);

//仕様を確認: { head, specs, domains }。件数だけを数え、本文は読まない
//  400 domain_required、413 reconstruction_material_too_large
lapilli::Json spec_check(db::Connection& db, const std::string& pid);

//フラグメントを返す: 未処理の断片と、案を作る資料の全体。sprint が空ならすべての断片
//  400 no_pending_fragments、413 reconstruction_material_too_large
lapilli::Json load_material(db::Connection& db, const std::string& pid, const std::string& sprint);
//{ total, items: { id, revision, excerpt }[] }
lapilli::Json fragments_result(const lapilli::Json& material);

//体系の案を返す: LLM に作らせ、確かめ、未確定の案として保存する。接続は持たずに呼ぶ (LLM を待つ間は借りない)
//  cancel が立てば子プロセスを止めて routes::generation::LlmCancelled。そのとき案は残らない
lapilli::Json propose(const http::AppContext& app, const std::string& pid, const lapilli::Json& material, const std::atomic<bool>* cancel = nullptr);
//{ proposal, changes[] (100 件まで), deferred, rejected }
lapilli::Json structure_result(const lapilli::Json& proposal);

//シーンの地図を返す: map は routes::load_scene_map。{ scenes, edges, unplaced }
//  触れる changes は、そのシーンに置いた仕様を書き換える物。新しい仕様は unplaced に入る
lapilli::Json scene_graph_result(const lapilli::Json& map, const lapilli::Json& plan);

//シーンの詳細を返す。途中で消されていれば 404 scene_not_found
lapilli::Json scene_detail(db::Connection& db, const std::string& pid, const std::string& layout, const lapilli::Json& map, const lapilli::Json& plan);

}
