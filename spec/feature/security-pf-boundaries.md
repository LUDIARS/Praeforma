# Pf の資料・相談の権限境界

Actio: `actio:526a7153-a690-457c-84fe-4acfe3f2cf51`。対象は P1〜P3 のみ。P3 (AI 相談) は 2026-12-06 に機能ごと廃止した ([persistent-llm-window.md](persistent-llm-window.md))。

## 確定設計

- P1: 管理者の `CONFLUENCE_ORIGIN` を HTTPS の origin として検証する。資料 URL も同じ origin、userinfo なしに限定する。送信 URL は設定 origin と検証済みページ番号から組み立て、redirect はすべて拒否する。未設定・不正設定は明示エラー。資格情報や外部応答本文をエラーへ含めない。
- P2: 資料の全ルートに認証と既存 `requireRole` を適用する。読取りは全 project role、作成・削除は既存 reference 仕様に従い owner/planner。rid 操作は projectId と id を同時に SQL 条件へ入れ、越境と不存在は同じ 404。作成・一覧の target も pid 所属を検査する。未実装の更新 API は追加しない。
- P3: (廃止) AI 相談の機能は撤去した。Pf のサーバーから Claude の相談を実行する経路は無い。
- 実装開始の既存認可ルートは別操作として維持する。相談応答をコマンド・提案実行・委託として解釈しない。local Origin guard は維持する。

## 契約

C-5 buildConfluenceRequest(url, origin): 成功時の URL は設定 HTTPS origin 内、redirect は error、userinfo は無い。
C-6 referenceBelongsToProject(reference, projectId): reference の projectId が要求 projectId と一致するときだけ true。
C-7 (廃止) buildConsultationPolicy は AI 相談の廃止とともに撤去した。

## 検証計画

Augur plan の回帰テスト優先方針に従い、P1 の origin 偽装・redirect、P2 の非 member・別 pid/rid・別 target を対で記述する。ネットワーク・CLI は偽物、DB はメモリ内のみ。ユーザーの明示許可がないためテスト・起動・実通信は実行しない。契約集計の未観測を合格扱いしない。

CLI 制限の根拠: https://code.claude.com/docs/en/cli-reference 。この境界はモデルへ提供する能力を制限するもので、CLI バイナリ自体の侵害に対する OS sandbox の保証ではない。
