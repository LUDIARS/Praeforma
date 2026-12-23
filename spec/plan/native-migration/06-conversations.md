# 担当06: 会話とドメイン候補

正本の仕様は [screen-flow.md](../../feature/screen-flow.md) §5 と [business-domain-proposals.md](../../feature/business-domain-proposals.md)。挙動は Node 版のまま写した。

## 移した経路 (`/api/projects/{pid}` から)

| 経路 | C++ (`native/src/pf/areas/a06_conversations/`) | 転送の打ち切り |
|---|---|---|
| `GET・POST /conversations`、`POST /conversations/{cid}/messages` | `conversations.cpp` | POST は 140 秒 |
| `POST /conversations/{cid}/messages/{mid}/apply` | `conversations.cpp`・`apply.cpp` | 30 秒 |
| `GET・POST /domain-proposals` | `domain_proposals.cpp` | POST は 140 秒 |

- `prompt.cpp`: 会話の指示の組み立てと、返答の読み取り (`extractJson`・`chatOnce`・`normalizeReply`)
- `js_value.cpp`: 型の決まっていない提案の値を、JS の式と node-postgres に通したときと同じにする部品
- `write_core.hpp` に `check_transition_refs` と `require_ui_domain` を足した (中身は既存の関数を呼ぶだけ)

140 秒は、Anatomia (15 秒) と `claude` (120 秒) を続けて待つ 135 秒より長くするため。背景処理は無い。

## 分かったこと

- 提案は LLM の JSON をそのまま保存するので、型が違うことがある。Node 版は `TypeError: label.slice is not a function` のような文言を `failed.error` に出し、
  配列は Postgres の配列の書き方 (`{"a","b"}`) で text 列に入る。どちらも同じにした。
- `failed.error` には Postgres の文言も出る。Node は `error: 本文` だけなので、libpq の `ERROR:` と `DETAIL` を除く。一意の衝突の判定も本文だけで見る (DETAIL には利用者の値が入る)。
- 要件の `acceptance` が配列でないと、要件を保存した後に失敗する。要件は残り、反映済みの印は付かない (Node 版のまま)。
- 返答の保存に失敗したとき (NUL を含む返答など) は、利用者の発言だけが残る。消すのは返答を得られなかったときだけ (Node 版のまま)。
- `claude` と Anatomia を待つ間は DB の接続を持たない。

## 残した差

- 管理イベントの `origin`: Node 版は適用した要件に `ai` を付ける。`events::ManagementChange` に `origin` が無いので、送信側 (担当08) が付けられるようになるまで既定の `human` になる。
- Anatomia の `domain-view` への要求に、Node の fetch が付ける `Accept: */*` が無い (`net/outbound`)。突き合わせでは Accept を比べていない。
- 提案の中の対にならないサロゲート (`"\ud83d"`): Node 版は jsonb が拒んで 500、C++ 版は U+FFFD にして保存する (`json/js_parse` の決まり)。
- `claude` の出力の多バイト文字が読み取りの切れ目をまたぐと、Node 版の会話は文字化けしうる (コードを読んだ限り。試していない)。C++ 版はしない。
- `/domain-proposals` の表に無いメソッド・下の階層: Node 版は `use('*')` で役割を先に見るので、権限の無い人には 403。C++ 版は 404。
- `llm_bad_json` の `reason`: この範囲の応答には出ない (会話は文章として扱い、ドメイン候補は `invalid_domain_proposal` にまとめる)。直すものは無い。

## 確かめていないこと

- 本物の `claude` と Anatomia。相手はすべて代役。
- 120 秒の時間切れ、SF- の採番が同時にぶつかったときのやり直し、Windows でのビルド。
