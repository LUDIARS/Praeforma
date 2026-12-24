// Domain: live-review
#pragma once
//「シーンに反映」(§17.5) の純粋な部分: lib/revision-layout-link.ts と lib/revision-layout-applied.ts の写し
#include <optional>
#include <string>

#include "lapilli/json.hpp"

namespace pf::live_review {

//保存されたシーン (行の revision を canvas.revision に入れた文書)
struct StoredScene {
	std::string layout_id;
	double revision = 0;
	lapilli::Json document;
};

//toStoredScene: payload (jsonb) と revision の行から
StoredScene to_stored_scene(const std::string& layout_id, lapilli::Json payload, double revision);

struct LayoutLink {
	bool ok = false;
	std::string reason;	//revision_layout_not_linked | revision_layout_aspect_mismatch
	const lapilli::Json* frame = nullptr;
	const lapilli::Json* element = nullptr;
};

//findLayoutLink: scene.frameId のフレームの部品のうち dynamic.source が target.id のものがちょうど 1 つ、
//  無ければ id が target.attrs.pfId のもの。欠け・2 つ以上・変形つきは not_linked、縦横比が 1% を超えて違えば aspect_mismatch
LayoutLink find_layout_link(const lapilli::Json& shot, const lapilli::Json& item, const StoredScene* scene);

struct PlacedRect {
	double x = 0, y = 0, width = 0, height = 0;
};
//layoutTargetRect: toRect (0..10000) にフレームの大きさを掛けて Math.round
PlacedRect layout_target_rect(const lapilli::Json& to_rect, const lapilli::Json& frame);

struct LayoutPlan {
	bool ok = false;
	std::string reason;	//not_linked / aspect_mismatch / invalid_scene
	lapilli::Json detail;	//invalid_scene のときの error.flatten()
	lapilli::Json document;
	std::string element_id;
	std::string frame_id;
};
//planLayoutApply: 部品を toRect に動かした文書を sceneSaveSchema に通し、revision + 1 にする
LayoutPlan plan_layout_apply(const lapilli::Json& shot, const lapilli::Json& item, const StoredScene* scene);

//parseLayoutApplied: 保存した JSON の文字列から、形の合う記録だけを残す (読めなければ [])
lapilli::Json parse_layout_applied(std::string_view text);
//recordLayoutApplied: 同じ指摘が既にあれば空
std::optional<lapilli::Json> record_layout_applied(const lapilli::Json& applied, const lapilli::Json& entry);

}
