// Domain: concept-sheet
#pragma once
//画面の候補 (lib/concept-sheet-candidates.ts) と、画像 (data URL) の確認 (lib/concept-sheet-input.ts)
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"

namespace pf::concept_sheets {

using lapilli::Json;

constexpr std::size_t kSceneImageMaxBytes = 4 * 1024 * 1024;
constexpr std::size_t kSceneImagesTotalMaxBytes = 16 * 1024 * 1024;
constexpr std::size_t kSceneImagesMax = 6;

struct SceneImage {
	std::string label;
	std::string mime_type;
	std::string digest;
	std::string bytes;
};

//形式・種類・中身が合わなければ 400 invalid_scene_image、4 MiB を超えれば 413 scene_image_too_large
SceneImage decode_scene_image(const std::string& label, const std::string& data_url);
//sha256(JSON.stringify([[label, digest], …]))
std::string images_digest(const std::vector<std::pair<std::string, std::string>>& label_digests);

//生成に渡す 1 枚。ref は版に残す指し先 { visualId, digest, kind, label, note }
struct SceneCandidate {
	SceneImage image;
	Json ref;
	bool featured = false;
};

//人が選んだビジュアル (選んだ順)。重複・削除済み・別プロジェクトのものは 400、合計 16 MiB を超えれば 413 scene_images_too_large
std::vector<SceneCandidate> resolve_selected_visuals(db::Connection& db, const std::string& project_id, const std::vector<std::string>& ids);
//前回の版の候補。残っていなければ既定、それも無ければ 422。payload は最新版の行のもの
std::vector<SceneCandidate> resolve_base_candidates(db::Connection& db, const std::string& project_id, const Json& payload, const std::string& created_by);
//defaultCandidateVisualIds (shared/project-visual.ts): キービジュアル → 一押し → コンセプトアート
std::vector<std::string> default_candidate_ids(std::vector<Json> visuals);

//版が指すビジュアルの行 (画像ごと)。refs の visualId から引く
std::vector<Json> find_visuals(db::Connection& db, const std::string& project_id, const std::vector<std::string>& ids, bool include_deleted = false);

}
