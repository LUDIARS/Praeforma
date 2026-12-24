// Domain: concept-sheet
#pragma once
//企画概要書の自動更新 (PF-CS-11) へ「材料が変わった」と知らせる口 (Node 版の onMaterialChange)
//  specs・constraints・ux-goal の書き込みと visuals の更新・削除が 2xx で終わったとき、http/app.cpp が 1 か所で呼ぶ
//  (各ルートからは呼ばない)。受け手は areas/a03_concept_sheets が差し込む
#include <functional>
#include <string>
#include <string_view>

namespace pf::events {

using MaterialListener = std::function<void(const std::string& project_id)>;

void set_material_listener(MaterialListener listener);
void notify_material_change(const std::string& project_id);

//ルート (メソッドと表のパス) が材料を変える書き込みか
bool is_material_route(std::string_view method, std::string_view route_path);

}
