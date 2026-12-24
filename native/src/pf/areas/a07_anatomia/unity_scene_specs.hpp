// Domain: screen-flow
#pragma once
//Unity のシーン要件の入力の検査 (routes/unity-scene-specs.ts)
#include <string>

namespace pf::areas::a07 {

//bindInput の refine: Assets か Packages の下の .unity。空の段・"."・".."・逆斜線・制御文字は不可
bool is_scene_path(const std::string& path);
//sceneGuid: 32 桁の 16 進で全部 0 は不可 (400 invalid_scene_guid)。小文字にして返す
std::string scene_guid(const std::string& guid);

}
