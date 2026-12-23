# C++ 移行 02: WebSocket `/ws/edit`

`server/src/ws/collab.ts` を `native/src/pf/areas/a02_collab/` へ移した。複数人モードだけで動く (個人用モードでは Node 版と同じく受けない)。
REST のルートと背景処理は無いので、転送の表 (`server/src/lib/native-routes/02-collab.ts`) は空のまま。

## 移したもの

- 接続 `/ws/edit?project=<pid>` と、最初の `auth` での利用者の決定。`auth_required` は close 4001、`invalid_token` は close 4002。
- `hello`・`presence` (参加した順)・`cursor`・`op`・`ping` (30 秒)・`pong`・`error` (`bad_json`・`bad_op`)。
- `edit_sessions` への記録と切断時刻、`edit_ops` への追加 (id と時刻を返す)、同じ project のほかの参加者への配送。DB が拒んでも配送は続き、`id` と `created_at` は `null`。

| ファイル | 役目 |
|---|---|
| `collab.cpp` | 参加者の一覧、1 接続の処理、送る文字列 |
| `message.cpp` | 届いた 1 通の読み方 (`JSON.parse` と `typeof` の確認)、DB へ渡す文字列 |
| `area.cpp` | `prepare` で `Runtime` を受け取り、`configure` で Portus の `websocket_upgrade` に設定する |

## 分かったこと

- 参加者の一覧はイベントループのスレッドだけが触る。token の検証・DB・64 KiB を超えるメッセージの読み取りは `Runtime` の背景スレッドで行い、`EventLoop::post` で戻す。
- 1 接続の中は、前の 1 通の DB が終わるまで次を始めない。`pong` だけは届いた時に見る。背景のスレッドが混んでいても、応答した相手を切らないため。
- 停止の後に背景の仕事の続きがループへ戻ることがある。`Runtime` が止まったら `runtime` と `app` に触らないようにした (ctest を並べて動かしたときの異常終了で見つけた)。
- 対にならないサロゲートのエスケープ (`"\ud800"`) は、配送では元の形で返る。`json/js_parse` は U+FFFD にするので、ここは Portus の `JsonLoneSurrogate::keep` を使う。
- libpq へは NUL で終わる文字列を渡すので、NUL を含む値は途中で切れて保存される。Node 版では Postgres が拒むので、渡す前に同じ失敗にした (`db_text`)。

## 残した差

| 場面 | Node 版 | C++ 版 |
|---|---|---|
| `project` が無い・空 | 応答せずに切る | 403 |
| パス | `/ws/edit` で始まれば受ける (`/ws/edit/`・`/ws/editor` など) | `/ws/edit` だけ。ほかは普通の HTTP として答える |
| 切り替えの要求 | `Sec-WebSocket-Version` は 8 と 13。`Sec-WebSocket-Protocol` の先頭を返す | 13 だけ。サブプロトコルは返さない。400 の本文の文言も違う |
| 前の 1 通の処理中に届いたメッセージ | 待たずに始めるので、順番が入れ替わりうる。`auth` の検証中に届くと `auth_required` で切れる | 届いた順に処理する |
| 上限 | 1 通 100 MiB。送信待ち・処理待ち・接続数・入れ子に上限なし | 1 通は同じ。送信待ちと処理待ちは 1 接続 256 MiB (超えたら切る)、接続数は HTTP と合わせて 1024、入れ子は 4096 段 |
| close を送った後、相手を待つ時間 | 30 秒 | 5 秒 |

プロセスの停止はどちらも close フレームを送らずに切れ (相手には 1006)、`disconnected_at` は書かない。1001 で閉じるには `main.cpp` の停止の順 (先にループを止める) を変える必要があり、行っていない。

## 検査

- 突き合わせ `native/tests/parity/suites/02-collab.mjs`: 参加者 5 接続と断られる接続。受けたメッセージの中身と順、close の番号と理由、`edit_sessions`・`edit_ops`・`audit_log`。
- ctest `native/tests/areas/02_collab_tests.cpp`: ping と応答しない相手の切断 (間隔を縮める)、続けて送ったときの順番、壊れたフレーム、処理待ちの上限、DB が使えないとき。

## 確かめていないこと

- 実際の Cernere・ブラウザからの接続、Windows、長時間・多人数の接続。同梱のクライアント (`web/`・`libraries/`・`Packages/`) に `/ws/edit` を使うものは無い。
- `Runtime` の背景スレッドは 4 本で、ほかの範囲の長い処理 (生成や同期) と共用する。4 本とも埋まっている間は、参加と `op` の配送がその終わりまで待つ。全範囲がそろった後に確かめる。
