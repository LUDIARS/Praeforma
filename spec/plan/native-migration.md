# Praeforma の C++ 移行 (調査と計画案)

依頼: 2026-12-13「Pf (Praeforma) を C++ にする。クラウドで調査対応する」。
この文書は調査の結果と計画の案で、§6 の判断が決まるまで実装には入らない。
決まったら「決まったこと」の節を足して正本にする (Excubitor `spec/plan/native-migration.md` と同じ形)。

## 1. 前例と共通部品 (2026-12-13 時点の LUDIARS)

| リポ | 移行の形 | Pf に効く点 |
|---|---|---|
| Excubitor `native/` | C++20・Lapilli native。小さい CLI → 共通部品 → 常駐 → HTTP の前段 (未移植ルートは Node へ転送) の順。Node 版との出力一致 (parity) を完了条件にする | 段の切り方、parity の取り方、「Node 側を変えたら同じ PR で C++ 側も直す」運用 |
| Canalis `native/` | C++20・Boost.Beast・nlohmann_json・Lorica。TS と C++ を並べ、利用者を切り替えてから TS を消す | 依存の固定と検査記録、golden fixtures |
| Discutere `native/` | 全面移植。`native/docs/PORTING.md` に TS → C++ の書き換え規約。画面 (HTML/JS) は移植せず静的配信。**Cernere PASETO v4.public の検証を C++ で実装済み** | 規約をほぼそのまま使える。PASETO を再利用できる |
| Actio `cpp/` | Portus C++ (C++23)・libpq。HTTP と `/ws` を同じポートで受ける。直接接続 (ローカル持ち主) から先に移し、公開・認証付き経路は後段 | Pf の WebSocket collab と、個人用モードを先に移す方針がそのまま当てはまる |

共通部品:

- **Portus C++** (`portus/cpp`, `a3cf046`): poll の単一イベントループ + ワーカー。HTTP ルータ・本文上限・WebSocket (同一ポートの Upgrade)・HTTP(S) クライアント・ログ (秘匿キーのマスク)・JSON・UUID。依存は OpenSSL と Lorica だけ。
- **Lapilli native** (`native/`): JS 互換の JSON/文字列・子プロセス (木ごと kill)・`claude -p` / `codex exec` の one-shot・Beast の HTTP サーバ/クライアント。WebSocket サーバは無い。Pf の `lib/lapilli` (`f4aa7d5`) に既に入っている。
- **Lapilli cpp/sqlite**: システムの SQLite3 の薄いラッパー (prepared statement と bind のみ)。書き方は Portus に揃えてある。
- **Lorica**: 入力の上限 (`input_budget` / `checked_*`) と hardening フラグ。

## 2. Pf の現状 (棚卸し)

| 範囲 | 規模 | 中身 | C++ での扱い (案) |
|---|---|---|---|
| `server/src` (テスト除く) | TS 約 17,200 行・約 200 ファイル | Hono のルート 39 ファイル・約 194 エンドポイント、lib 6,800 行、db 3,400 行、ws 250 行 | 移す |
| `server/src` のテスト | 58 ファイル・約 190 件 (`node:test`) | 純粋ロジック中心 | 同じ観点で ctest に移す |
| `shared/` | TS 約 2,200 行・40 ファイル | server と web の両方が import (web 側 98 ファイルが参照) | server が使う分は C++ に写す。web 側は TS のまま残す (§5) |
| `web/` | TS/TSX 約 10,600 行 (React 19・three.js・mermaid) | 画面 | **移植しない**。ビルド済み `web/dist` を C++ が静的配信する (Discutere と同じ) |
| DB | SQLite (個人用の既定) と Postgres (複数人・`PRAEFORMA_LOCAL_STORAGE=postgres`) を Drizzle の二重方言で持つ。migration 29 本、SQLite スキーマ 545 行 | 移す。SQL は方言ごとに手で書く (prepared statement / libpq のパラメータ付きクエリ) |
| `server/contracts` + `augur.contracts.json` | log-weaver の observe 契約 18 件 | 対象関数を C++ に移したら、契約の置き場を決める (§6 D5) |
| `Packages/` (Unity UPM)、`libraries/browser-overlay` | HTTP の利用者 | 変えない。API の URL・JSON の形を保つ |
| `libraries/native-overlay` | 既に C++ (Tela) | 変えない |

npm 依存で置き換えが要るもの:

| Node / npm | 使い所 | C++ (案) |
|---|---|---|
| hono・@hono/node-server・hono/body-limit・hono/cors | 全ルート | Portus `HttpServer` / `RouteDef` / 本文上限 / ミドルウェア |
| ws | `/ws/edit` (presence・op broadcast・ping) | Portus `http_websocket` (同一ポート) |
| drizzle-orm・better-sqlite3・pg | 永続化 | Lapilli `cpp/sqlite` と libpq |
| paseto | Cernere トークン検証 (複数人モード) | Discutere の `cernere_service_token/paseto_v4_public` を Lapilli へ移して共有 |
| zod | 入力検証 (39 ファイル) | 手書きの検証関数。エラー応答の JSON の形は今のまま |
| ulid | ID 採番 | 自前 (Crockford base32 + 単調性)。既存 ID と同じ形式 |
| @ludiars/one-shot・node:child_process | `claude -p` (scene-editor・spec-versions・manuals・domain-proposals・conversations・llm-vision)、git (branch-snapshot)、astra-cli | Lapilli native `one_shot` / `process`、または Portus 側の子プロセス (§6 D1 で決める) |
| @ludiars/log-weaver | 構造化ログと契約観測 | Portus `log` |
| fetch | Notion・Confluence・Anatomia・Actio・Cc・管理イベント | Portus `net` (期限・応答上限必須。利用者指定 URL は private network 拒否) |

外部の利用者 (API 契約を変えてはいけない相手):

- Concordia `src/gen5-flow/adapters/praeforma-spec-sync.ts` ほか (`PRAEFORMA_URL` 経由)
- Actio の仕様照会 `/api/teams/:teamId/planning/praeforma/projects/...` (`PRAEFORMA_URL` 経由。Actio 側の C++ 移行でも未移行)
- Unity UPM `jp.ludiars.praeforma` (`/api/projects/...` の feedback・references ほか)
- Excubitor catalog (`excubitor.catalog.yaml`: `command`・`build_command`・`port 8889`・`/api/health`)

## 3. 目的と、目的にしないもの

- 目的 (前例と同じ): 常駐ごとの V8 のメモリ (Portus の計測で Node 約 62MB → C++ 約 6MB) と、npm の依存ツリー (脆弱性の受け口) を減らす。
- 変えないもの: HTTP の URL・メソッド・JSON の形とキー順・ステータスコード、WebSocket のメッセージ、DB のスキーマとデータ (移行前の SQLite / Postgres をそのまま読む)、Excubitor から見た起動・ポート・health、環境変数。
- 目的にしないもの: 機能追加、画面 (web/) の作り直し、spec の変更。移植中に見つけた不具合の修正は別 PR。

## 4. 形 (案)

```
native/
  CMakeLists.txt             C++23 (Portus に合わせる)。Lorica の hardening を当てる
  src/pf/<ディレクトリ>/      server/src を写す (routes・lib・db・ws・auth・middleware)
  src/pf/shared/             shared/ のうち server が使う分
  src/main.cpp               実行ファイル `praeforma`。local.ts / index.ts の起動
  tests/                     ctest (TS テストの移し替え + parity)
  tests/fixtures/            Node 版の入出力から作った golden
```

- 書き方の規約は Discutere `native/docs/PORTING.md` を土台にする (std::regex を使わない・async は同期 + ワーカー・外部入力は確保前に上限・JSON のフィールド名とキー順は TS のまま)。
- 移行中は Node 版を残し、C++ が前段で 8889 を受けて、移していないルートを Node 版へ転送する (Excubitor 段4 と同じ)。転送先の Node は別ポートで loopback のみ。

## 5. shared/ の扱い

`shared/` は web と server の両方が import しているので、server 側だけ C++ にすると同じ計算が TS と C++ の 2 か所に分かれる (concept-sheet・spec-versioning・project-visual・scene 系・tela 書き出しなど)。

- server が使う関数だけを C++ に写す。web はそのまま TS の `shared/` を使う。
- 二重化した関数は、TS 版の入出力を fixtures に書き出して C++ が同じ JSON / バイト列を出すことを CI で確かめる (`tela-*-export` は既に Tela の契約テストとバイト一致を見ている)。
- `shared/` を変える PR は C++ 側も同じ PR で直す (Excubitor の運用と同じ)。この規則を CLAUDE.md に足す。

## 6. 決めてほしいこと

| # | 内容 | 推奨 | 他の案 |
|---|---|---|---|
| D1 | HTTP/WS の基盤 | **Portus C++**。WebSocket を同じポートで受けられるのは Portus だけで、Actio が同じ構成 (Portus + libpq) で動いている。子プロセス・one-shot は Lapilli native から必要分だけ使うか、Portus 側へ足す | Lapilli native (Beast)。Excubitor / Discutere と揃うが、WebSocket サーバを新たに作る必要がある |
| D2 | 移す順番と範囲 | **個人用 SQLite モード (Excubitor catalog の起動経路) を先に全部移す**。Postgres・Cernere PASETO・`requireAuth` / `requireRole` の複数人経路は後段。後段まで複数人モードは Node 版で動かす | 両モードを群ごとに同時に移す (SQL を 2 方言同時に書くので 1 段が重くなる) |
| D3 | 移行方式 | **C++ を前段にし、未移植ルートを Node へ転送**。群ごとに parity を取りながら切り替えられ、切り戻しは catalog の command を戻すだけ | 全部移してから一度に切り替え |
| D4 | Node 版の退役 | 全ルートの parity と 1 週間の実運用で問題が無ければ `server/` の TS を消す。`server/scripts` の migrate・sqlite-to-postgres は退役まで Node のまま | Postgres の複数人経路が移るまで `server/` を残し続ける |
| D5 | augur 契約 (log-weaver observe 18 件) | 対象関数を C++ に移したら契約も C++ の ctest に移し、`augur.contracts.json` から外す | Augur に C++ 対応を入れる (Augur リポ側の作業) |
| D6 | PASETO の置き場 | Discutere の実装を Lapilli へ移して Pf と Discutere で共有 (Lapilli 側の PR) | Pf にコピー |

## 7. 段 (1 段 = 1 PR 以上。完了条件は Node 版との一致)

| 段 | 中身 | 完了条件 |
|---|---|---|
| 0 土台と物差し | `native/` の CMake・依存の固定 (Portus・Lorica・Lapilli・SQLite・OpenSSL)・CI (Linux / Windows)・`/api/health` (DB 停止時も `db: "down"` で返す)・`web/dist` の静的配信と SPA の `/*`・Node への転送。parity 用に、固定した SQLite fixture に対する Node 版の応答を記録するスクリプト | 空の `praeforma` が両 OS でビルドでき、health と画面が出て、他は全部 Node 版の応答と一致 |
| 1 読み取りの中核 | projects・domains・objects・layouts・specs・transitions・widgets の GET、`/api/auth/me` (個人用) | 記録した GET が全件一致 (キー順まで) |
| 2 書き込みの中核 | 同じ群の POST/PATCH/DELETE、audit、楽観ロック、ULID | 同じ初期 DB に同じ操作列を流して、応答と DB の行が一致 |
| 3 仕様・設計の群 | spec-fragments・spec-versions・spec-sprints・ux-design (workspace・contracts・todos)・data-design・domain-definitions・project-constraints・visuals・ux-goal・concept-sheets・manuals・export・acceptance-summary と、それが使う `shared/` | 群ごとの parity と、移した TS テストが ctest で通る |
| 4 外部連携 | one-shot (`claude -p`) を使うルート、Notion sync (outbox 含む)、reference-content (Notion/Confluence/Google Docs)、Anatomia、Cc・管理イベント、branch-snapshot (git)、astra-cli、project-events | 偽のサーバ / 記録した応答で一致。本物には繋がない。token をログに出さない |
| 5 WebSocket と複数人モード | `/ws/edit`、Postgres (libpq、方言ごとの SQL)、Cernere PASETO、`requireAuth` / `requireRole`、assets・feedback・references・acceptance runs | 2 クライアントでの broadcast、認可エラーの応答一致、Postgres の隔離 DB で一致 |
| 6 切り替えと退役 | `excubitor.catalog.yaml` の `command` / `build_command` を C++ へ、README・CLAUDE.md・spec の更新、Node 版の削除 (D4) | 実運用 1 週間でエラーなし |

各段で守ること:

- DB のスキーマは変えない。C++ 側から migration を足すときも `server/migrations/NNN_*.sql` の規則 (DROP 禁止・IF NOT EXISTS) に従う。migration の実行は段6まで Node の `npm run migrate` のまま。
- 個人用モードの説明に合わせて複数人経路の `requireAuth` / `requireRole` を外さない。
- 通常起動に secret の新しい供給経路を足さない (CLAUDE.md)。

## 8. 必要なリポジトリ

| リポ | 用途 | このセッションでの扱い |
|---|---|---|
| LUDIARS/Portus | HTTP/WS 基盤 (D1) | 読んだ (公開リポ)。採用時は `native/` から固定 commit で取り込む |
| LUDIARS/Lapilli | sqlite・one-shot・process。Pf の `lib/lapilli` サブモジュール | 読んだ。PASETO を移すなら Lapilli 側に PR (D6) |
| LUDIARS/Lorica | 入力上限・hardening | 読んだ |
| LUDIARS/Discutere | PORTING.md の規約、PASETO v4.public の実装 | 読んだ |
| LUDIARS/Actio | Portus + libpq の前例。Pf API の利用者 | 読んだ |
| LUDIARS/Excubitor | 段の切り方・parity の前例。catalog の起動側 | 読んだ |
| LUDIARS/Concordia | Pf API の利用者 (gen5-flow の仕様同期など) | 読んだ。API を変えないので変更は不要の見込み |

Lapilli / Discutere へ書き込むのは D6 を決めてから。

## 9. 見積もりの目安

server TS 17,200 行 + shared 2,200 行 + テスト約 190 件。Canalis (TS 4,200 行) が 7 段、Actio は段階 5 の途中。Pf は Canalis の約 4〜5 倍の量で、DB の二重方言と WebSocket がある分さらに重い。段0〜2 で個人用モードの中核が C++ で動くところまでを最初の区切りにする。
