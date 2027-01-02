// Domain: native-server
#pragma once
//段5・6 で Node から移す範囲を担当ごとに分けた口。app.cpp と main.cpp はこの一覧だけを見る
//  1 つの範囲 = areas/aNN_<名前>/ + cmake/areas/NN-<名前>.cmake + server/src/lib/native-routes/NN-<名前>.ts
//  範囲を増やすときだけ areas.cpp の一覧を直す。既にある範囲の中身は、その範囲のファイルだけで完結させる
#include <vector>

#include "pf/http/app.hpp"
#include "pf/runtime/runtime.hpp"
#include "portus/http.hpp"

namespace pf::areas {

struct Area {
	const char* name = nullptr;
	//HTTP を組み立てる前に、app へ部品を差し込む (token の検証など)
	void (*prepare)(http::AppContext& app, Runtime& runtime) = nullptr;
	//API のルート。ハンドラには認証済みの利用者 (current_identity) と、AppError を JSON にする包みが付く
	std::vector<portus::RouteDef> (*routes)(const http::AppContext& app) = nullptr;
	//ルートの外の設定 (WebSocket の受け口、本文の上限など)
	void (*configure)(portus::HttpServerOptions& options, const http::AppContext& app) = nullptr;
	//背景処理。サーバが待ち受けた後に 1 回呼ぶ。app は停止まで生きる
	void (*start)(Runtime& runtime, const http::AppContext& app) = nullptr;
};

const std::vector<Area>& all();

Area auth_projects();		//01 複数人モードの認証、projects / members の書き込み
Area collab();				//02 WebSocket /ws/edit
Area concept_sheets();		//03 企画概要書の生成・自動更新
Area notion_sync();			//04 Notion 同期
Area studio();				//05 要件定義モード (Studio)、UX の Anatomia の根拠
Area conversations();		//06 会話・ドメイン候補
Area anatomia();			//07 Anatomia 突合・ドメイン定義の保存・Unity のシーン要件
Area management();			//08 Cc 連携・管理イベント・最近の出来事
Area references();			//09 参照資料・フィードバック・アセット
Area acceptance_events();	//10 受け入れの event・評価・終了、ブランチの写し
Area service_link();		//12 ほかのサービスからの読み取り (サービス間の接続。設定したときだけ開く)
Area declared_frontend();	//13 Pf の画面 (/ui。UX・仕様・シーン) と、各サービスのシーンの確認

}
