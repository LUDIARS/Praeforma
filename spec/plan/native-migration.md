# Praeforma の C++ 移行

依頼: 2026-12-13「Pf (Praeforma) を C++ にする。クラウドで調査対応する」。
この文書は移行の正本。§0 が決まったこと、§1 以降は調査と計画。
次の作業の指示書 (Astra への引き継ぎ、2026-12-15) は [native-migration-handoff.md](native-migration-handoff.md)。

## 0. 決まったこと (2026-12-13)

1. Portus と Lorica は、それぞれの部分で必要に応じて使う (D1)。HTTP は Portus C++、ハードニングと入力上限は Lorica。
2. 画面 (`web/`) は移植しない。ビルド済み `web/dist` を C++ が配信する。
3. Genius (Gn) 連携は使っていないので移植しない。Node 版からも削除する (#18、2026-12-14)。
4. それ以外は §6 の推奨どおり: 個人用モードを先に移す (D2、保存先は 6. で Postgres に変えた)、Node 版の退役は全ルートの一致と実運用 1 週間の後 (D4)、
   augur 契約は移した関数ごとに C++ の ctest へ移す (D5)、PASETO の検証の置き場 (D6) は 9. で Portus に決めた。
5. D3 (移行中の振り分け) は「C++ を前段に置く」から**「Node 版を前段に置き、移したルートだけを C++ へ転送する」**に変えた。
   Portus のルータは段数の決まったパスしか一致させず (ワイルドカード無し)、ハンドラに生のクエリ文字列を渡さないので、
   移していない任意のルートをそのまま Node 版へ中継できない。Node 版 (Hono) なら転送の middleware を足すだけで済む。
   全ルートを移し終えた段6で C++ が 8889 を受ける。
6. (2026-12-14) **C++ 版の保存先は Postgres だけにする。個人用モードも Postgres** (「個人用も Postgres にする」)。
   Postgres を正本にする方針は spec/feature/postgres-primary.md (2026-11-19) で決まっている。SQLite の方言は C++ へ移さない。
   - C++ 版は `PRAEFORMA_LOCAL_MODE=1` + `PRAEFORMA_LOCAL_STORAGE=postgres` + `PRAEFORMA_DATABASE_URL` だけで動く (Node 版と同じ変数。新しい secret の渡し方は足さない)。それ以外の構成では起動しない。
   - Node 版から C++ への転送も、Node 版がこの構成で動いているときだけ行う (同じ Postgres を読む)。
   - 普段使いの個人データは今 SQLite にある。C++ 版を使い始める前に、postgres-primary.md の切り替え手順 (Postgres の用意・migration・`migrate:sqlite-to-postgres` での写し・catalog の環境) を人が行う。
   - 突き合わせ (`native/tests/parity/local-parity.mjs`) は使い捨ての Postgres クラスタを立て、`server/scripts/migrate.ts` を当ててから行う。
   - Windows の SQLite3 の入手方法の問題は無くなった。Windows では libpq (PostgreSQL のクライアント) が要る (未確認)。
7. (2026-12-15) **Pf は画面の指示と仕様のドキュメント整理に絞る** (spec/feature/praeforma.md §0)。C++ へ移すのは「残す」機能だけにする。
   「外す候補」の機能はコードを消さずに Node 版に残し、C++ への移行の対象から外す (いったん b)。消すかどうかは後で決める。
   移行の対象:
   - 画面: layouts・シーンエディタ (`layouts/:lid/scene-editor`)・widgets・review-overlay・visuals・transitions・scene-map・ux-design (キャンバス・画像解析と、シナリオ・ユースケース)・ux-goal・constraints
   - 画面を作る元のノード: domains・objects (今のドメイン / オブジェクト / レイアウトから画面を作る仕組み)
   - 仕様: specs・spec-fragments・spec-sprints・spec-versions・manuals・export・revision-tasks (ライブレビューの仕様修正タスク。2026-12-22 に移した。下の段の表の「3 仕様修正タスク (T7)」)
   - 土台: projects・`/api/auth/me`・health・web/dist の配信
   移行の対象から外すもの (Node 版に残す): data-design・domain-definitions・domain-proposals・concept-sheets・studio・conversations・
   anatomia・cc (管理イベント)・notion-sync・references・feedback・acceptance (run・要約)・branch-snapshot・events・unity-scene-specs・assets。
   このうち data-design・domain-definitions・acceptance は方針の前に C++ へ移してある。C++ 側も消さずに置き、直さない (Node 版を変えたら転送の表から外す)。
   段4 (外部連携) は、残す機能が使う `claude -p` (画像解析・マニュアルの生成・版の案) に小さくする。(対象の絞り込みは 8. で取り消した)
8. (2026-12-23) **7. で対象から外した機能も含めて、全部 C++ へ移す** (K.M.「3つともおすすめどおり」。問いは「12/15 に Node に残すと決めた機能 (Studio、Notion 同期、企画概要書など) も移す」)。
   - 作業は枝 `feat/cpp-native` で行い、範囲ごとの PR をこの枝へ入れる。main へのマージは K.M. が行う。
   - 範囲は 10 に分ける。範囲ごとの状態と「分かったこと」は [native-migration/](native-migration/) の `NN-*.md` に書く (この文書を同時に書き換えない)。共通の土台は [native-migration/00-foundation.md](native-migration/00-foundation.md)。
   - 今の Node 版の挙動をそのまま写す (直すなら Node と C++ を同じ PR で、別に決めてから)。
   - 切り替え (catalog・README の起動口)、個人データの SQLite から Postgres への移し替え、Node 版の削除は含めない。D4 のとおり、全ルートの一致と実運用の後に決める。
   - SDK と同梱クライアント (`libraries/`・`Packages/jp.ludiars.praeforma`・Ergo の `ergo_live_review`) は移さない。C++ に直接つないでも同じに動くことを `native/tests/parity/suites/00-sdk.mjs` で確かめる。
9. (2026-12-24) **PASETO の検証は Portus の実装を使う** (D6、K.M.「Portus のまま」)。当初の「Lapilli へ移して共有」はやめ、Lapilli 側の PR は出さない。
   Portus に npm `paseto` 3.x と同じ条件の検証があり、段5 の土台がすでにそれを使っている (`native/src/pf/areas/a01_auth_projects/paseto.*`)。コードは変えない。

段の状態:

| 段 | 状態 |
|---|---|
| 0 土台と物差し | 済 (2026-12-13、2026-12-14 に Postgres へ切り替え)。`native/` の CMake・`praeforma-native`・`/api/health`・`web/dist` の配信・Origin 検査・CORS・キャッシュ無効化、ctest 4 本、Node 版との突き合わせ `native/tests/parity/local-parity.mjs` (27 件一致)、CI `.github/workflows/native.yml` (Linux)。Windows のビルドは未確認 |
| 1 読み取りの中核 | 完了 (2026-12-14、Postgres へ切り替え済み)。`/api/auth/me` と、projects/{pid}・members・domains (一覧・詳細と継承した required_attrs)・objects (一覧・詳細)・layouts 一覧・transitions (一覧・詳細)・specs (一覧・詳細と `shared/spec-terms` の未解決事項) の GET。Node 版の転送 middleware (`server/src/lib/native-forward.ts` の `NATIVE_ROUTES`、`PRAEFORMA_NATIVE_URL` は loopback の http だけ受け、C++ が落ちていれば Node で応える)。突き合わせは Node 直・C++ 直・Node 経由 C++ の 3 者で一致。projects 一覧 (`GET /api/projects`: NFKC + 小文字の検索・チーム・git の更新順の並び) も移した (突き合わせ 63 件一致)。layouts/{lid} (#17 で project に絞った版。配置とカメラつき) も移し、段1の読み取りはそろった (69 件一致)。widgets は GET が無い |
| 2 書き込みの中核 | 完了 (2026-12-14)。domains の POST・PATCH・DELETE (zod の検証と同じ 400 の detail、409、audit_log、ULID)。突き合わせは同じ初期 DB に同じ操作列を Node 直・C++ 直・Node 経由 C++ で流し、応答と書き込み後の domains・audit_log の行を比べる (`native/tests/parity/write-parity.mjs`、53 件一致)。objects の POST・PATCH・DELETE と attrs の一括置き換えも移した (#24 で project に絞った版)。layouts (作成・更新・削除、配置の一括置き換え、cameras) も移した (designer の経路を含めて 172 件一致)。specs (作成・楽観ロックつき更新・削除、targets・acceptance の置き換え) も移した (229 件一致)。transitions (参照の検証・一意の索引の 409・version の楽観ロック) と widgets の POST (UI domain・object・attrs・配置を一度に) も移し、段2の書き込みはそろった (286 件一致) |
| 3 仕様・設計の群 | 途中 (2026-12-14)。プロジェクトの制約 (`/constraints` の GET・POST・PUT・DELETE。種類ごとの並び、版一致の更新・削除、`expectedRevision` を `Number()` で読む DELETE) と UX/Goal (`/ux-goal` の GET・PUT。省いた欄を残す、キャッチコピーの origin) を移した。programmer と削除済み project の経路を含めて 363 件一致。仕様の断片 (`/spec-fragments` の一覧・処理結果での絞り込み・件数・整理の TODO・登録 (同じ出来事の再送)・実装の状態) とスプリント (`/spec-sprints` の一覧・未割り当て・作成・詳細・断片の追加と外し) も移した (viewer の経路を含めて 472 件一致)。データ設計 (`/data-design` の GET・PUT。`shared/data-design-validation.ts` の意味の決まり、初回作成と版一致の置き換え、形を外れた保存済みの 500) も移した (497 件一致)。ビジュアル素材 (`/visuals` の一覧・1 枚・登録・更新・削除。data URL の種類と署名、4 MiB の上限、1 プロジェクト 30 枚、版一致の更新・削除、企画概要書の版が使うものは削除の印だけ付けて残す) も移した (597 件一致)。UX 設計 (`/ux-design/scenarios` の一覧・作成・作業面・更新、ユースケースの作成・更新、キャンバスの置き換え、境界の判断、根拠の記録) も移した (711 件一致)。画像解析の候補の反映 (`/canvas/image-analysis/:id/apply`。候補の要素 id の付け直し、足した後のキャンバスの検査) も移した (728 件一致)。ドメインの定義 (`/domain-definitions` の一覧、コアへのビジネスドメインの所属 (循環の確認)、要件との関連付け) も移した (783 件一致)。機能マニュアル (`/manuals` の材料の一覧・一覧・1 件 (根拠の新しさ: 要件・断片の材料と skill の sha256)・レビューした文書の保存 (版一致、言い換えの検査)) も移した (849 件一致)。マニュアルの生成 (`POST /manuals/generate`) は Claude を呼ぶので段4で移す。受け入れの run (`/acceptance/runs` の一覧・1 件・開始、結果の送信) と受入状態の要約 (`/acceptance/summary`) も移した (905 件一致)。event の受け取り・評価・run の終了 (`/runs/:rid/events`・`evaluate-events`・`finish`) は Node のメモリの event buffer を共有し、式の読み違いは V8 の `JSON.parse` の文言をそのまま保存するので Node に残す。書き出し (`/export`) と企画概要書 (`/concept-sheets`) は画面名・ドメイン名などの並びに `localeCompare` を使うので、概要の TODO と同じく照合の扱いを決めてから移す。定義の保存 (`PUT /domain-definitions/:did`) は Anatomia の目録を見るので段4で移す。境界の解析・画像解析 (候補を作るところ)・Anatomia の根拠は Claude と Anatomia を呼ぶので段4で移す。概要の TODO (`/ux-design/definition-todos`) は並びに `localeCompare` (ICU の照合) を使うので、照合の扱いを決めてから移す。仕様の版 (`/spec-versions` の一覧、未確定の案、案の確定、変更ごとの採否を決めた確定、リリース) も移した (1004 件一致)。案を作る経路 (`POST /reconstructions` は `claude -p` を呼ぶ。`/reconstructions/external` もそれと同じメモリ上の多重実行の印を使う) は段4で移す |
| 3 照合 (T1) | ICU による `js_locale_compare` を追加。ルートは未変更 |
| 3 遷移図 (T2) | 移植済み |
| 3 書き出し (T3) | 移植済み |
| 3 UX定義TODO (T4) | 移植済み |
| 3 シーンエディタ・レビュー (T5) | 移植済み |
| 3 仕様修正タスク (T7) | 移植済み (2026-12-22、Actio `actio:b866d2fa-fe5a-4c0a-a67b-4f2a231cabaa`)。`/revision-tasks` の 7 本 (提出・一覧・1 件・画像・状態の変更・画像の削除・「シーンに反映」)。検査・題名・断片の本文・状態の表・結び付きと位置の計算は `native/src/pf/live_review/`、Node 版で作った期待値 (`native/tools/gen-live-review-fixtures.mjs` → `native/tests/fixtures/live-review.json`) との一致を ctest で確かめる。「シーンに反映」はシーンの書き込みと同じトランザクションで行い、Node 版の 409 `revision_layout_apply_unavailable` は返さない。表は `spec_revision_tasks`・`spec_revision_task_images` を gen-pg-schema に足した。転送の middleware は画像の `x-content-type-options`・`content-security-policy` も返す |
| 4 残す機能の候補生成 (T6) | シーンの部品提案・画像解析、UX の境界・画像解析、マニュアル生成、仕様案の生成・外部登録の POST 7 本を移植 |
| 5 残り全部 | 移植済み (2026-12-23、枝 `feat/cpp-native`)。10 の範囲。記録と残した差は [native-migration/](native-migration/)。本物の外部サービス (Cernere・Notion・Anatomia・Concordia・Codex・Claude など) は未確認。Windows は 2026-12-24 から CI でビルド・ctest・Node 版との突き合わせを流す (手順は native/README.md) |
| 5 道具と契約 | 移植済み (2026-12-24)。`praeforma-native` の migrate・db-init・snapshot と、D5 の契約の対応。[記録](native-migration/11-tools.md) |
| 6 切り替え | 未着手 |

T7 で分かったこと:

- 提出の再送の判定 (PF-LR-1) は受け取った本文の生のバイト列の SHA-256 で行う。転送の middleware は本文を作り直さずに渡す (`native-forward.test.ts` で確かめる)。
- `Buffer.from(value, 'base64')` は base64 以外の文字を飛ばし、`=` で止まる。C++ の `decode_base64` も同じ読み方にした (保存する前に zod で base64 の文字だけと確かめるので、応答には出ない)。
- 詳細の `layoutLinks` は指摘の ID をキーにしたオブジェクトで、JS のキーの順 (配列の添字になるキーを数の昇順で先に) を写す。
- (2026-12-23 に実行済み。1135 件一致。`payload_sha256` は送った本文のハッシュと一致することを確かめてから比べる) 突き合わせ (`write-parity.mjs` の「revision」の手順と、2 表の写し) は足したが、使い捨ての Postgres と Node・C++ のサーバを起動するので、この PR の作業の中では流していない。

段4で分かったこと:

- T6 の D1 は HTTP / WS が Portus、CLI は固定済みの Lapilli native の `one_shot` / `process`。引数は配列、資料は標準入力。シーンの 2 本と仕様案の 2 本はそれぞれプロジェクト単位で排他し、マニュアルはさらに全体で 2 件まで。
- `write-parity.mjs` で Node を毎回起動し、偽 CLI の引数・標準入力、応答、保存結果を比較する。UX のドメイン一覧にはローカルの HTTP サーバーを使う。実サービスには接続しない。
- CLI は 1 回 120 秒、既存の Node 転送は 30 秒で打ち切る。転送元で 502 になっても処理が完了する可能性がある。自動再送しない。

段0で分かったこと:

- Portus main (`a3cf046`) の `cpp/src/log/sink.cpp` は、augur が足した include が `#ifdef _WIN32` の中にあり、Windows 以外でビルドできない。
  Portus PR #6 で直り (main `0c68522`)、Pf はそこに固定して当て布を外した。
  重複したクエリキーを Hono と同じく先勝ちで読むための `ctx.raw_query` は Portus PR #8 で入り、段2で main `1ac5e49` に上げた。
- Node 版は `new URL()` で解いたパス (`..`・`%2e`・`\` を段として解く) で web/dist を引く。native も同じ正規化をしてから引く。

段1で分かったこと:

- (Postgres) Drizzle は timestamptz を Postgres のテキスト出力のまま受け、`new Date(text)` (V8 の旧形式の解釈) で Date にする。年 0..49 → 2000 年代・50..99 → 1900 年代、BC・秒つきの時差・infinity は Invalid Date (JSON で null)、マイクロ秒は切り捨て。C++ は同じ規則で読み (`v8_date_from_pg_timestamptz`)、Node で作った期待値と ctest で突き合わせる。jsonb は JSON.parse のあと、文字列ならもう一度 JSON.parse を試す (Drizzle の PgJsonb)。bigserial は Number()、real は parseFloat。
- (Postgres) C++ の表定義 (`native/src/pf/db/schema.cpp`) は Drizzle の Postgres スキーマから生成する (`native/tools/gen-pg-schema.mjs`)。列の並びが select() のキー順になる。
- (Postgres) 新しい Postgres に `npm run migrate` を当てると 014 で必ず失敗していた (文の分割が plpgsql の `$$` 本体を切る)。#19 で直した。

- Lorica は Lapilli native と同じ `cab4f12` に揃えた (`8ca65b8` では Lapilli native の `lines.cpp` が `input_budget` の代入削除でビルドできない)。JSON の出し方 (JS と同じ数値表記・キー順) は Lapilli native `Lapilli::core` を使う。
- Portus の `ctx.query` はクエリ・JSON 本文・パスの引数を混ぜて後勝ちで返す (Hono は最初の値)。段2から C++ は `ctx.raw_query` を Hono 4.13 の `getQueryParam` と同じ手順で読む (`native/src/pf/http/hono_query.*`、期待値は Node の Hono から作る)。
- Node 版 `GET /api/projects/:pid/layouts/:lid` は layout を project で絞らず、個人用モードには `cameras` 表が無かった。#17 で直し、C++ へは直した版を移した。
- JS の `toLowerCase` (spec-terms の指標の突き合わせ) は、Node から作った表 (`native/tools/gen-js-lower.mjs` → `native/src/pf/text/js_lower_table.inc`) で同じ結果にする。Final_Sigma も ICU と同じ判定。全コードポイントの結果を ctest で Node と突き合わせる (期待値は `native/tools/gen-text-fixtures.mjs`)。Node の Unicode 版が上がったら作り直す。
- JS の `normalize('NFKC')` (プロジェクト一覧の検索) も Node から表を作る (`native/tools/gen-js-nfkc.mjs` → `native/src/pf/text/js_nfkc_table.inc`)。JS からは結合クラスも正準分解の対も引けないので、NFD の並べ替えと NFC の合成の振る舞いから求め、作った表で書いた NFKC を生成時に Node と突き合わせる (全コードポイントと乱数列)。ICU を C++ に入れないのは、Node の ICU と版がずれると結果が変わるため。
- プロジェクト一覧の git の更新順は、Node 版と同じく git を起動せず `.git/logs/HEAD` の末尾 64 KiB を読む (`native/src/pf/git/activity.cpp`)。置き場所は `PRAEFORMA_GIT_REPOS_ROOT`、無ければリポジトリの親。60 秒覚える。

段2で分かったこと:

- 本文は Hono の `c.req.json()` (= `JSON.parse`) と同じに読む (`native/src/pf/json/js_parse.*`)。不正な UTF-8 は U+FFFD、先頭の BOM は外す、数は double (1e400 は Infinity)、同じキーは後の値で最初の位置。Lapilli の JSON は孤立サロゲート・不正 UTF-8・桁あふれを拒むので使わない。違いが残るのは、JSON の中の孤立サロゲートのエスケープ (C++ は U+FFFD) と入れ子の深さ (C++ は 4096 まで)。
- zod v3 の検証は C++ に写した (`native/src/pf/zod/zod.*`)。エラー文・`flatten()` の形・未知キーの除去・出力のキー順まで、Node の zod から作った期待値と ctest で突き合わせる。
- Node 版がそのまま 500 を返すもの (int 列のあふれ、更新での名前の重複、attrs の value が null・無い・key の重複) も同じ 500 にしている。attrs の置き換えは消してから入れるので、500 のときは attrs が消えたまま残る (Node 版と同じ)。直すなら Node と C++ を同じ PR で。
- zod の `z.union` は、選択肢の検査が「dirty (検査だけ落ちた)」か「aborted (型が違う)」かで出す問題が変わる (最初の dirty の問題、無ければ "Invalid input")。C++ の写しも aborted を持ち回る。
- Node 版の配置の一括置き換えは object_id が他 project の object でも置ける (参照だけで書き換えはしない)。C++ も同じにしている。直すなら Node と C++ を同じ PR で。
- specs の作成・更新・削除は企画概要書の自動更新 (PF-CS-11) を予約する。予約は Node 版が持つ (段4で移す) ので、Node の転送 middleware が C++ の 2xx を見て同じ project で知らせる (`materialChangeProject`)。C++ に直接書いた場合は予約されない。
- zod は `.strict()` (知らないキーの問題)・`.finite()`・`superRefine` (spec-terms の id 重複) も写した。期待値は `shared/spec-terms.ts` のスキーマそのものから作る。
- JSON.parse はオブジェクトのキーを、配列の添字になるもの ("0"〜"4294967294" の正準形) を数の昇順で先に並べる。strict の問題文の並びに出るので C++ の本文読みも同じに並べる。
- Node 版の specs で、作成時の acceptance の id は本文にあっても使わず ULID (置き換えでは本文の id を使う)。domain の target が無い作成は 400 `domain_required`。同じ target が 2 つあると、spec の行は残ったまま 500 になる。C++ も同じにしている。
- zod の `.default(v)` も写した。`partial()` で optional に包まれると、無いときに既定値は入らない (transitions の updateSchema)。
- (段5 で変更: C++ も管理イベントを送るので、有効なときも転送する。`shouldForward` は無くした) 管理イベント (Concordia) が有効なときは、C++ がまだイベントを出さないので Node は書き込みを転送しない (`shouldForward`)。書き込みの転送は、C++ に繋がらないとき (ECONNREFUSED) だけ Node で応え、ほかの失敗は 502 `native_unavailable` (二重に書かないため)。
- 本文の上限は Portus が 16 MiB (413)、Node 版は全体の上限なし。ビジュアルの登録 (本文は約 5.35 MiB まで) を受けるために 1 MiB から上げた。

段3で分かったこと:

- T5: シーン保存では全レイヤーの参照を調べ、版と生存を SQL で同時に確認する。manifest のハッシュには可変の ID や日時が入るため、同じ DB の Node が返した本文と全バイトを比較する。Actio はテスト内の HTTP サーバーで代用。解析と候補生成は Node に残す。

- T4: 旧 parent_id と明示的な所属の両方を数える。削除済み project に対しても有無だけを見る。

- T3: 画面・要件・ドメイン名などは en-US 順、Mermaid のグループキーは UTF-16 順。固定 ID の入力ではダウンロード時のヘッダーと本文をバイト単位で比べる。

- T2: 位置は全件の所属を確認してからまとめて保存する。キャプチャの Cache-Control は最終的に noStoreResponses が上書きする。

- T1: `localeCompare` は引数省略時に `en-US`、日本語指定時に `ja` を明示する。ICU の版で順序が変わり得るため、`native/tools/gen-collate-fixtures.mjs` で Node の期待値を作り、ctest でシステムの ICU と比べる。Windows での ICU の入手方法は未確認。

- constraints・ux-goal の書き込みも企画概要書の材料なので、`MATERIAL_CHANGE_ROUTES` に足した (段2の specs と同じ扱い)。
- zod の `regex(re, message)` の message は fieldErrors にそのまま出る (`catchcopy_single_line`)。C++ の `regex` に message を足した。
- 制約の一覧は SQL で作成順に読み、種類の順に安定ソートする (Node の `Array.prototype.sort` は安定)。
- `hono/body-limit` は上限を超えると HTTPException(413) を投げ、`app.onError` は AppError でないものを 500 `internal_error` にする。C++ も 500 を返す (`route_util` の `enforce_body_limit`)。ビジュアルの登録だけは `onError` で 413 `scene_image_too_large` にしている。この 413 は突き合わせで比べない。`@hono/node-server` は読まなかった本文を 500 ms だけ読み捨てて接続を閉じるので、遅い環境では応答の前に切れることがある。
- `@hono/node-server` は読まなかった本文のある接続を 500 ms 後に閉じる。突き合わせの要求は keep-alive で接続を使い回さない (`lib.mjs` の `send` は `agent: false`)。使い回すと次の要求が閉じかけの接続に乗って socket hang up になる。
- Node 版の一意制約の 409 (`isUniqueConflict`、23505) は、C++ では `INSERT … ON CONFLICT DO NOTHING RETURNING` で行が返らなければ 409 にしている (UX の判断・根拠)。一意制約を 409 にしない書き込み (シナリオの同じ名前など) は Node 版と同じく 500。
- Node の `Buffer.from(s, 'base64')` は 4 文字に満たない末尾の 1 文字を捨てる。C++ の data URL の読み取りも同じにした (`design_core.cpp` の `decode_scene_image`)。
- 作成時刻で並ぶ一覧は、同じ ms に作った行が ULID の乱数で並ぶ。突き合わせの手順は作成を ms ずつずらす (`delay`)。
- zod の `literal` と `discriminatedUnion` を足した。literal は値が無くても Required でなく `Invalid literal value, expected 1`。判別の値が当たらなければ `Invalid discriminator value. Expected ...` (位置は判別のキー)。
- 機能マニュアルの言い換えの検査は `/\b(?:API|…)\b|スキーマ|…|<\/?[a-z][^>]*>/giu` を使う。u と i が両方あるので、ASCII の語には `ſ` (U+017F) と `K` (U+212A) も当たり、`\b` の単語の文字にもこの 2 つが入る。C++ は正規表現を使わず、code point の列を左から同じ順に試して写した (`manuals.cpp` の `language_terms`)。
- 案の確定は、作ったときの資料と今の資料を `isDeepStrictEqual` で比べる。保存した案は jsonb でキーの順が変わるので、C++ はキーの順を問わずに比べる (`fragment_core.cpp` の `deep_equal`)。版の記録の id は DB のトリガーが `md5(random())` で作るので、突き合わせは 32 桁の 16 進の id を伏せて比べる。
- 受入状態の要約の最新 run は `Date#getTime` (ms) で比べ、同じなら id の大きい方。Postgres の µs の違いは無視されるので、C++ は ms までの ISO 文字列で比べる。
- 根拠の新しさは要件の材料の `JSON.stringify` の sha256。受け入れ条件は id の順に並べるので、突き合わせで有効な受け入れ条件を 2 つ以上置くと、id の乱数で構成ごとに要約が変わる。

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
- **Lapilli cpp/sqlite**: システムの SQLite3 の薄いラッパー (prepared statement と bind のみ)。書き方は Portus に揃えてある。(§0 の 6 で SQLite を移さないことにしたので使わない。Postgres は libpq を直接包む `native/src/pf/db/pg.*`)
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
| drizzle-orm・better-sqlite3・pg | 永続化 | libpq (§0 の 6。SQLite は移さない) |
| paseto | Cernere トークン検証 (複数人モード) | Portus の PASETO の検証 (§0 の 9) |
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
- 移行中は Node 版が 8889 を受け、移したルートだけを loopback の C++ へ転送する (§0 の 5)。段6で C++ が 8889 を受ける。

## 5. shared/ の扱い

`shared/` は web と server の両方が import しているので、server 側だけ C++ にすると同じ計算が TS と C++ の 2 か所に分かれる (concept-sheet・spec-versioning・project-visual・scene 系・tela 書き出しなど)。

- server が使う関数だけを C++ に写す。web はそのまま TS の `shared/` を使う。
- 二重化した関数は、TS 版の入出力を fixtures に書き出して C++ が同じ JSON / バイト列を出すことを CI で確かめる (`tela-*-export` は既に Tela の契約テストとバイト一致を見ている)。
- `shared/` を変える PR は C++ 側も同じ PR で直す (Excubitor の運用と同じ)。この規則を CLAUDE.md に足す。

## 6. 決めてほしいこと

| # | 内容 | 推奨 | 他の案 |
|---|---|---|---|
| D1 | HTTP/WS の基盤 | **Portus C++**。WebSocket を同じポートで受けられるのは Portus だけで、Actio が同じ構成 (Portus + libpq) で動いている。子プロセス・one-shot は Lapilli native から必要分だけ使うか、Portus 側へ足す | Lapilli native (Beast)。Excubitor / Discutere と揃うが、WebSocket サーバを新たに作る必要がある |
| D2 | 移す順番と範囲 | (2026-12-14 に変更: 個人用モードの保存先は Postgres。§0 の 6) **個人用モード (Excubitor catalog の起動経路) を先に全部移す**。Postgres・Cernere PASETO・`requireAuth` / `requireRole` の複数人経路は後段。後段まで複数人モードは Node 版で動かす | 両モードを群ごとに同時に移す (SQL を 2 方言同時に書くので 1 段が重くなる) |
| D3 | 移行方式 | (決定は §0 の 5) 当初の推奨は C++ を前段にして未移植ルートを Node へ転送 | 全部移してから一度に切り替え |
| D4 | Node 版の退役 | 全ルートの parity と 1 週間の実運用で問題が無ければ `server/` の TS を消す。`server/scripts` の migrate・sqlite-to-postgres は退役まで Node のまま | Postgres の複数人経路が移るまで `server/` を残し続ける |
| D5 | augur 契約 (log-weaver observe 18 件) | 対象関数を C++ に移したら契約も C++ の ctest に移し、`augur.contracts.json` から外す | Augur に C++ 対応を入れる (Augur リポ側の作業) |
| D6 | PASETO の置き場 | (決定は §0 の 9) **Portus の実装を使う** | 当初の推奨は Discutere の実装を Lapilli へ移して Pf と Discutere で共有。ほかに Pf にコピー |

## 7. 段 (1 段 = 1 PR 以上。完了条件は Node 版との一致)

| 段 | 中身 | 完了条件 |
|---|---|---|
| 0 土台と物差し | `native/` の CMake・依存の固定 (Portus・Lorica・Lapilli・libpq・OpenSSL)・CI・`/api/health` (DB 停止時も `db: "down"` で返す)・`web/dist` の静的配信と SPA の `/*`。Node 版と同じ DB・web/dist で応答を突き合わせるスクリプト | `praeforma-native` がビルドでき、health と配信が Node 版の応答と一致 |
| 1 読み取りの中核 | Node 版に転送の middleware (移したルートの表、`PRAEFORMA_NATIVE_URL` が無ければ何もしない)。projects・domains・objects・layouts・specs・transitions・widgets の GET、`/api/auth/me` (個人用) | 記録した GET が全件一致 (キー順まで) |
| 2 書き込みの中核 | 同じ群の POST/PATCH/DELETE、audit、楽観ロック、ULID | 同じ初期 DB に同じ操作列を流して、応答と DB の行が一致 |
| 3 仕様・設計の群 | spec-fragments・spec-versions・spec-sprints・ux-design (workspace・contracts・todos)・data-design・domain-definitions・project-constraints・visuals・ux-goal・concept-sheets・manuals・export・acceptance-summary と、それが使う `shared/` | 群ごとの parity と、移した TS テストが ctest で通る |
| 4 外部連携 | one-shot (`claude -p`) を使うルート、Notion sync (outbox 含む)、reference-content (Notion/Confluence/Google Docs)、Anatomia、Cc・管理イベント、branch-snapshot (git)、astra-cli、project-events | 偽のサーバ / 記録した応答で一致。本物には繋がない。token をログに出さない |
| 5 WebSocket と複数人モード | `/ws/edit`、Cernere PASETO、`requireAuth` / `requireRole`、assets・feedback・references・acceptance runs | 2 クライアントでの broadcast、認可エラーの応答一致、Postgres の隔離 DB で一致 |
| 6 切り替えと退役 | `excubitor.catalog.yaml` の `command` / `build_command` を C++ へ、README・CLAUDE.md・spec の更新、Node 版の削除 (D4) | 実運用 1 週間でエラーなし |

各段で守ること:

- DB のスキーマは変えない。C++ 側から migration を足すときも `server/migrations/NNN_*.sql` の規則 (DROP 禁止・IF NOT EXISTS) に従う。migration は Node の `npm run migrate` と C++ の `praeforma-native migrate` のどちらで当ててもよい (2026-12-24)。
- 個人用モードの説明に合わせて複数人経路の `requireAuth` / `requireRole` を外さない。
- 通常起動に secret の新しい供給経路を足さない (CLAUDE.md)。

## 8. 必要なリポジトリ

| リポ | 用途 | このセッションでの扱い |
|---|---|---|
| LUDIARS/Portus | HTTP/WS 基盤 (D1) | 読んだ (公開リポ)。採用時は `native/` から固定 commit で取り込む |
| LUDIARS/Lapilli | sqlite・one-shot・process。Pf の `lib/lapilli` サブモジュール | 読んだ。PASETO は移さない (§0 の 9) |
| LUDIARS/Lorica | 入力上限・hardening | 読んだ |
| LUDIARS/Discutere | PORTING.md の規約、PASETO v4.public の実装 | 読んだ |
| LUDIARS/Actio | Portus + libpq の前例。Pf API の利用者 | 読んだ |
| LUDIARS/Excubitor | 段の切り方・parity の前例。catalog の起動側 | 読んだ |
| LUDIARS/Concordia | Pf API の利用者 (gen5-flow の仕様同期など) | 読んだ。API を変えないので変更は不要の見込み |

D6 は Portus に決めたので (§0 の 9)、PASETO のために Lapilli / Discutere へ書き込むことはない。

## 9. 見積もりの目安

server TS 17,200 行 + shared 2,200 行 + テスト約 190 件。Canalis (TS 4,200 行) が 7 段、Actio は段階 5 の途中。Pf は Canalis の約 4〜5 倍の量で、DB の二重方言と WebSocket がある分さらに重い。段0〜2 で個人用モードの中核が C++ で動くところまでを最初の区切りにする。
