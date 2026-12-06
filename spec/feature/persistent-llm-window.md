# Pf内の永続AI相談ウインドウ (廃止)

2026-12-06 に廃止した。PF-CHAT-1〜6 は無効。

## 廃止の理由

- 相談の実行は、相談専用の 1 つの OAuth トークン (`PRAEFORMA_CONSULTATION_OAUTH_TOKEN`) で行っていた。owner/planner の全員がこのトークンを使えるため、個人の契約を他人に使わせる形になり、Anthropic の Consumer Terms (アカウントを他人が使える状態にしない) に抵触する。
- 利用実績がなかった。

## 代わりの手段

仕様の相談は、各自の Claude Code でワークスペースのローカルスキル `/pf-consult` を使う (Castra `.claude/skills/pf-consult/`)。スキルはローカルの Pf API から仕様を読み、相談の結果を仕様フラグメントとして登録するのは利用者が確認したときだけにする。

## 撤去したもの

- `/api/projects/:pid/llm-chat` ルート、`LlmChatService`、`CliConsultationRunner`、`buildConsultationPolicy` (契約 C-7) とそのテスト
- ヘッダの「AI相談」ボタンと `LlmChatWindow`

## 残すもの

- `llm_chats` テーブル (migration 015)。migration 方針で `DROP TABLE` を使わないため残す。新しく書き込む経路は無い。
- 相談経由で登録済みの仕様フラグメント (`sourceEventId` が `llm-chat:` で始まるもの)。
