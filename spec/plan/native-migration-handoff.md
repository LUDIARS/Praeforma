# C++ 移行の引き継ぎ (Astra 向け指示書)

2026-12-15 時点 (main `7c7613d`)。Praeforma (Pf) の C++ 移行を、ここから Astra が引き継ぐ。
移行の正本は [native-migration.md](native-migration.md)。この文書は「次に何を、どの順で、どう確かめて進めるか」だけを書く。
食い違ったら native-migration.md と CLAUDE.md を優先する。

## 1. 最初に読むもの

1. `CLAUDE.md` (触ってよい範囲・migration の規則・C++ 移行の規則)
2. `spec/feature/praeforma.md` §0 (いまの方針: 画面の指示と仕様の整理に絞る)
3. `spec/plan/native-migration.md` §0 (決まったこと。特に 6 = 保存先は Postgres だけ、7 = 移行の対象)、段の状態の表、「段N で分かったこと」
4. `server/src/lib/native-forward.ts` の `NATIVE_ROUTES` (どのルートを C++ へ移したかの一覧)

## 2. 決まっていること

- **移行の対象は「残す」機能だけ** (native-migration.md §0 の 7)。対象外の機能 (data-design・domain-definitions・concept-sheets・Studio・
  Anatomia/Cc・Notion・references・feedback・acceptance など) は、コードを消さずに Node 版に残す。消すかどうかは利用者が後で決める。
- **C++ に ICU を入れる** (2026-12-15、利用者の判断「A」)。Node の `localeCompare` と同じ並びを C++ で出すため。
- 画面 (`web/`) は移植しない。C++ はビルド済みの `web/dist` を配信する。
- 移行中の振り分けは、Node 版が前に立ち、移したルートだけを C++ へ転送する (`PRAEFORMA_NATIVE_URL`)。
- C++ の保存先は Postgres だけ (`PRAEFORMA_LOCAL_MODE=1` + `PRAEFORMA_LOCAL_STORAGE=postgres` + `PRAEFORMA_DATABASE_URL`)。
- **まだ決まっていないこと: Node 版の不具合を直すか。** 決まるまで、C++ は Node 版の挙動 (不具合を含む) をそのまま写す。
  対象は次のとおり。
  - attrs のキーが null・無い・重複のとき、500 を返し、attrs は消えたまま
  - 別 project のオブジェクトを配置できる
  - object_id が無いとき・カメラ名が重複するとき・カメラの PATCH が空のときに 500
  - 途中で止まると一部だけ書かれる
  - bodyLimit を超えた本文が 413 でなく 500
  - 例外: 16 MiB を超える本文は、Portus の上限で 413 になる

## 3. 次の作業 (この順に、1 項目 = 1 PR)

### T1. ICU を入れる

- CMake: `find_package(ICU REQUIRED COMPONENTS i18n uc)` を足し、`praeforma-native` に `ICU::i18n ICU::uc` をリンクする。
- CI: `.github/workflows/native.yml` の Toolchain の apt に `libicu-dev` を足す。
- 比較の関数を `native/src/pf/` に置く (例: `pf/text/collate.{hpp,cpp}`)。Lapilli は別リポなので手を入れない。
  - `js_locale_compare(a, b, locale)`: V8 の `String.prototype.localeCompare` / `Intl.Collator` と同じにする。
    - 文字列は UTF-16 にしてから比べる
    - usage は sort、sensitivity は variant
    - 正規化は V8 と同じ設定にする。V8 は ECMA-402 の「正準等価な文字列は等しい」を満たすよう UCOL_NORMALIZATION_MODE を有効にしている
    - 結果は -1 / 0 / 1
  - 照合の器 (Collator) はロケールごとに 1 つ作って使い回す。ICU の Collator は const の compare ならスレッドをまたいで使える。
  - ロケール: `localeCompare(b)` (引数なし) は Node の既定ロケールになる。CI と個人用では `en-US` (`Intl.Collator().resolvedOptions().locale`)。
    `localeCompare(b, 'ja')` は `ja`。C++ は呼び出し元の Node コードと同じロケールを明示する。
- ctest:
  1. Node で期待値を作り、C++ の結果と照らす (段1の `v8_date_from_pg_timestamptz` と同じやり方)
  2. 入れる文字列: 大文字小文字・記号 (`B-2` と `B10`)・ひらがな / カタカナ / 漢字・濁点の合成済みと分解形・空文字・サロゲートペア
- 注意: Node が同梱する ICU (2026-12-15 の環境で 78.3) とシステムの ICU (Ubuntu 24.04 は 74) は版が違う。ふつうの文字で差が出ないことを ctest で確かめる。
  差が出る文字が見つかったら、native-migration.md の「分かったこと」に書く。Windows のビルドで ICU をどう入手するかは未確認。

### T2. scene-map (`server/src/routes/scene-map.ts`・`server/src/lib/scene-map.ts`)

- 移すルート:
  - GET `/api/projects/:pid/scene-map`
  - GET `/scene-map/scenes/:lid/capture`
  - PUT `/scene-map/positions` (bodyLimit 65536、超えたら 500)
- 並びに `localeCompare(…, 'ja')` を使う (シーン名・要件コード)。

### T3. 書き出し (`server/src/routes/export.ts`・`server/src/lib/export/*`)

- 移すルート: GET `/export/flow.mmd`・`/export/model.json`・`/export/spec.md`。
  - Content-Type は `text/vnd.mermaid; charset=utf-8` / `text/markdown; charset=utf-8`
  - `?download=1` のときは `content-disposition` を付ける
- 並び:
  - 画面名・ドメイン名・要件コード・Cc id は `localeCompare` (ロケール指定なし = en-US)
  - subgraph のキーは `[...keys].sort()` (UTF-16 の符号単位の順)
  - 画面の主ドメインは票数が多い順、同数ならドメイン id の `localeCompare`
- `load-model.ts` は ORDER BY の無い SELECT (objects・cc_links・spec_targets・object_attrs) を使う。
  C++ も同じ形の SQL を出して、Postgres の返す順に揃える。
- cc_links の表は生成スキーマ (`native/tools/gen-pg-schema.mjs`) に足す必要がある。

### T4. UX の定義 TODO (`server/src/routes/ux-definition-todos.ts`・`shared/domain-link-todos.ts`)

- GET `/api/projects/:pid/ux-design/definition-todos`。並びは種類の順 → `name.localeCompare` → `ref.localeCompare`。

### T5. シーンエディタの LLM を使わない部分と review-overlay

- シーンエディタ (`server/src/routes/scene-editor.ts`、`/layouts/:lid/scene-editor`) から移すのは GET `/required-parts`・GET `/`・PUT `/` だけ。
  POST `/suggest-parts` と `/analyze` は Claude を呼び、メモリ上の `activeAnalyses` を共有するので T6 で移す。
- review-overlay (`server/src/routes/review-overlay.ts`): GET `/manifest`・GET `/`。

### T6. 段4 (小さくしたもの): 残す機能が使う `claude -p`

- 移す範囲:
  - シーンエディタの suggest-parts / analyze
  - UX の解析・画像解析 (候補を作るところ)
  - マニュアルの生成 (`POST /manuals/generate`)
  - 仕様の版の案の登録 (`POST /spec-versions/reconstructions` と `/reconstructions/external`)
- **メモリ上の多重実行の印を共有するルートは、まとめて同じ PR で移す。**
  - spec-versions: `active`
  - scene-editor: `activeAnalyses`
  - manuals: `generating`
- 子プロセスの起動は、native-migration.md §6 の D1 の結論 (Lapilli native の `one_shot` / `process` か Portus 側) に従う。
  まだ決まっていなければ、先に案を書いて利用者に聞く。
- 突き合わせは、決まった応答を返す偽の `claude` 実行ファイルで行う。本物には繋がない。token をログに出さない。

## 4. 1 つの PR の進め方 (段3と同じ手順)

1. Node 版のルートと、それが使う `lib/`・`shared/` を読む。並び・型・エラーの順 (どの検査が先か) を書き出す。
2. 新しい表を読むなら、`native/tools/gen-pg-schema.mjs` の `TABLES` に足し、`native/src/pf/db/schema.hpp` に宣言してから作り直す。
   `schema.cpp` は手で書かない。
   ```
   (cd server && node --import tsx ../native/tools/gen-pg-schema.mjs > ../native/src/pf/db/schema.cpp)
   ```
3. `native/src/pf/routes/<群>.{hpp,cpp}` を書き、`native/src/pf/http/app.cpp` と `native/CMakeLists.txt` に足す。
   - 使える部品:
     - `route_util.hpp`: `parse_body`・`require_edit`・`require_live_project`・`enforce_body_limit`・`in_transaction`
     - `http/api.hpp`: `require_role`・`parse_pagination`・`record_audit`・`new_ulid`・`now_timestamp`
     - `db/rows.hpp`: `select_from`・`read_row`
     - `zod/zod.hpp`: zod の写し。問題の文言と順も Node と同じにする
4. `server/src/lib/native-forward.ts` の `NATIVE_ROUTES` に足し、`server/src/lib/__tests__/native-forward.test.ts` に「転送する」「Node に残す」の両方を足す。
   企画概要書の材料が変わる書き込みなら `MATERIAL_CHANGE_ROUTES` にも足す。
5. 突き合わせ `native/tests/parity/write-parity.mjs` に手順と DB の dump を足す。
   - 手順の書き方:
     - `body` / `path` に関数を渡すと、`ctx` (下ごしらえで作った id) を使える
     - `save` は応答の最初の値の id を `ctx` に入れる。`pick` は任意の値を入れる
     - `raw` は JSON でない本文を送る。`delay` は前の手順との間を空ける (ms)
     - `via: 'node'` は、どの構成でも Node 版へ送る。Node に残すルートで状態を作るときに使う
   - 下ごしらえの project:
     - `ctx.P` Writes・`ctx.U` UX Lab・`ctx.R` Versions は owner
     - `ctx.D` は designer、`ctx.V` は viewer
     - `ctx.G` は削除済み
     - Elsewhere は別 project
   - 決まった id の行が要るときは、下ごしらえの SQL で入れる。作成の API は id を付け直すことがある。
6. `spec/plan/native-migration.md` の段の状態と「分かったこと」を直す。
7. 確かめる。全部通ってから push する。
   ```
   (cd server && npx tsc --noEmit -p . && npm test)
   cmake -S native -B build-native -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build-native && ctest --test-dir build-native
   cmake -S native -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS=-fsanitize=address && cmake --build build-asan && ctest --test-dir build-asan
   npm run build:web
   node native/tests/parity/local-parity.mjs --native build-native/praeforma-native
   node native/tests/parity/write-parity.mjs --native build-native/praeforma-native
   node native/tests/parity/write-parity.mjs --native build-asan/praeforma-native
   ```
   `PF_WRITE_PARITY_SHOW=1` を付けると、手順ごとの応答が出る。手順が意図したことを試しているか、必ず目で確かめる。
   一致していても、別の理由の 400 で通っていることがある。
8. `claude/<話題>` のブランチで PR を作る。CI は harness と linux の 2 つ。両方が通り、競合が無ければ squash でマージしてよい
   (利用者の指示「CI 通ってたらマージして良い」、2026-12)。

## 5. 段3までで分かった落とし穴

- **keep-alive の使い回し**: `@hono/node-server` は読まなかった本文のある接続を、500 ms 後に閉じる。
  突き合わせの要求は keep-alive で使い回さない (`lib.mjs` の `send` は `agent: false`)。
- **bodyLimit**: `hono/body-limit` の超過は 500 `internal_error` になる (`enforce_body_limit`)。Portus の上限 (16 MiB) を超えると 413 で、ここは Node と違う。
- **時刻**:
  - Drizzle の timestamptz は ms に切り捨てられる
  - JS の `Date#getTime` で比べる所は、C++ では ms までの ISO 文字列で比べる
  - 同じ ms に作った行は ULID の乱数で並ぶので、手順に `delay` を入れる
- **jsonb はキーの順を変える**: 保存した JSON を Node の `isDeepStrictEqual` で比べる所は、C++ もキーの順を問わずに比べる (`fragment_core.cpp` の `deep_equal`)。
- **乱数の id**:
  - 受け入れ条件の id は、作成の API が付け直す
  - 版の記録の id は、DB のトリガーが `md5(random())` で作る (突き合わせでは伏せる)
  - 構成ごとに変わる値が応答に出るなら、正規化するか、順に頼らない材料にする
- **Node の一意制約の 409**: C++ では `INSERT … ON CONFLICT DO NOTHING RETURNING` で書く。Node で 500 になる一意制約は、500 のまま写す。
- **クエリの重複キー**: Hono の `c.req.query(k)` は先勝ち (`hono_query`)。`Number("")` は 0 になるので、空の値に注意する。
- **zod の写し**:
  - superRefine は、中身が aborted でなければ dirty でも呼ばれる
  - `.max()` を 2 度重ねると問題も 2 つ出る
  - u・i フラグの正規表現は ſ・K (ケルビン) も ASCII に畳み込む (`manuals.cpp`)
- **Node の `Buffer.from(s, 'base64')`**: 4 文字に満たない末尾を捨てる。

## 6. 触らないもの

- 他のリポジトリ (Portus・Lorica・Lapilli・Cernere など)。Portus に直しが要るときは、Portus 側の PR として別に頼み、Pf からは版を上げるだけにする。
- migration は `server/migrations/NNN_*.sql` に足す。DROP や型の変更は使わず、IF NOT EXISTS を使う。C++ 移行のためにスキーマは変えない。
- 複数人向け経路の `requireAuth` / `requireRole` を外さない。通常起動に secret の新しい渡し方を足さない。
- 移行の対象外の機能を消さない (消すかは利用者が決める)。移行済みの対象外 (data-design・domain-definitions・acceptance) の Node 版を変えるときは、
  C++ を直すか、`NATIVE_ROUTES` から外す。
