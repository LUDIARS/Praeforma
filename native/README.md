# Praeforma native (C++)

Node 版 `server/` の C++ 移植。計画と段の状態は [`spec/plan/native-migration.md`](../spec/plan/native-migration.md)。

保存先は Postgres だけ (SQLite は移さない。spec/plan/native-migration.md §0 の 6)。個人用モードは `PRAEFORMA_LOCAL_STORAGE=postgres` が要る
(SQLite の構成では起動を止める。終了コード 2)。複数人モードは Cernere の PASETO を検証する (`CERNERE_BASE_URL`)。

API のルートはすべて移した。表は `server/src/lib/native-routes/`、範囲ごとの記録と Node 版との差は [spec/plan/native-migration/00-foundation.md](../spec/plan/native-migration/00-foundation.md)。普段の起動口はまだ Node 版 (切り替えは段6)。
DB の表は `praeforma-native migrate` か Node 版の `npm run migrate -w server` で作る (同じ SQL と記録を使うので、どちらでもよい)。

## 依存

| 依存 | 用途 | 入手 |
|---|---|---|
| Portus `61f0b95` (`cpp/`) | HTTP サーバ・WebSocket・外向きの HTTP・PASETO の検証・チェーン・サービスどうしと利用者の確かめ | FetchContent (commit 固定、main) |
| Lorica `bf6e494` | ハードニング・入力上限・契約 | FetchContent (commit 固定、Lapilli native と同じ)。Portus の `find_package(Lorica)` も満たす |
| Celeritas `e8af198` | サービス間の接続 ([定義](../spec/interface/service-link.md)) | FetchContent (commit 固定、main)。Portus と Lorica は上の物を使う |
| Lapilli `native` (`Lapilli::core`) | JS と同じ JSON の出力・数値変換・文字列操作 | `lib/lapilli` サブモジュール (Node 側と同じ commit)。one_shot は ON、crypto・net は OFF |
| OpenSSL 3・libpq・ICU | — | システムのもの (`libssl-dev` / `libpq-dev` / `libicu-dev`)。突き合わせには PostgreSQL のサーバ (`initdb`・`pg_ctl`) も要る |

契約は共有ライブラリ `lorica_contracts` に入る。実行ファイルと同じフォルダに出るので、**移すときは一緒に運ぶ** (Windows は `lorica_contracts.dll`、
Linux は `liblorica_contracts.so.0`)。

手元の checkout を使うときは `-DFETCHCONTENT_SOURCE_DIR_PORTUS=<Portus>` / `-DFETCHCONTENT_SOURCE_DIR_LORICA=<Lorica>`。

## ビルドとテスト

C++23 のコンパイラ (GCC 13 / Clang 18 で確認) と CMake 3.24 以上。

```sh
git submodule update --init lib/lapilli
cmake -S native -B build-native -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-native
ctest --test-dir build-native --output-on-failure
# DB を使う C++ のテスト (DB_TEST_CASE)。使い捨ての Postgres を立てて渡す
node native/tests/db-tests.mjs --bin build-native [--pg-bindir /usr/lib/postgresql/16/bin]

# Node 版との応答突き合わせ (npm ci と npm run build:web の後)。使い捨ての Postgres クラスタを立てて migration を当てる
node native/tests/parity/local-parity.mjs --native build-native/praeforma-native [--pg-bindir /usr/lib/postgresql/16/bin]
node native/tests/parity/write-parity.mjs --native build-native/praeforma-native
# 一回限りのコマンド (migrate・db-init・snapshot)
node native/tests/parity/cli-parity.mjs --native build-native/praeforma-native
# 範囲ごとの突き合わせ (SDK・複数人モードを含む)。--only 04 のように選べる
node native/tests/parity/suite-parity.mjs --native build-native/praeforma-native
```

### Windows

GitHub Actions (`.github/workflows/native-windows.yml`) の MSVC で、ビルド・ctest・Node 版との突き合わせ (Linux と同じ 4 本) を流している。要るもの:

- Visual Studio (C++) と CMake
- OpenSSL 3 と PostgreSQL の配布物 (libpq)。`find_package` が標準の置き場所から見つける
- ICU 74.2。Unicode の公式の配布物 (`icu4c-74_2-Win64-MSVC2019.zip`) を展開し、環境変数 `ICU_ROOT` で場所を渡す。照合の結果が Linux の CI と変わらないように版をそろえる

```bat
cmake -S native -B build-native
cmake --build build-native --config Release --parallel
ctest --test-dir build-native -C Release --output-on-failure
```

突き合わせの道具には `--pg-bindir <PostgreSQL の bin>` を渡す (環境変数 `PGBIN` があれば要らない)。

動かすときは、ICU の `bin64`・PostgreSQL の `bin`・OpenSSL の `bin` を `PATH` に入れるか、DLL を実行ファイルと同じフォルダに置く。
PostgreSQL の include には別の版の ICU のヘッダが入っているので、CMake で上の ICU を先に見せている。

## 起動

```sh
PRAEFORMA_LOCAL_MODE=1 PRAEFORMA_LOCAL_STORAGE=postgres PRAEFORMA_DATABASE_URL=postgres://… PRAEFORMA_PORT=8890 build-native/praeforma-native
```

一回限りのコマンド (引数を付けるとサーバは起動しない。[記録](../spec/plan/native-migration/11-tools.md)):

```sh
PRAEFORMA_DB_ADMIN_URL=postgres://… PRAEFORMA_DATABASE_URL=postgres://… praeforma-native db-init   # role と database を作る
PRAEFORMA_DATABASE_URL=postgres://… praeforma-native migrate                                       # 表を作る・更新する
praeforma-native snapshot --project <pid> --url <Praeforma の URL> [--dir <作業ツリー>]              # 設計データの写しを .praeforma/ へ
```

環境変数は Node 版と同じ (`PRAEFORMA_PORT`・`PRAEFORMA_PUBLIC_URL`・`PRAEFORMA_ALLOWED_ORIGINS`・`PRAEFORMA_LOCAL_STORAGE`・
`PRAEFORMA_DATABASE_URL`)。接続文字列はログに出さない。`PRAEFORMA_REPO_ROOT` で web/dist と `server/package.json` の基点を指定できる
(無ければ実行ファイルの場所と作業ディレクトリから上へ探す)。Excubitor の catalog はまだ Node 版を起動する。
ほかのサービスからの読み取りと書き込みは、`PRAEFORMA_SERVICE_LINK_KEY` などを設定したときだけ開く (C++ だけの設定。一覧は [service-link.md](../spec/interface/service-link.md#待受))。

### Node 版から転送する (移行中)

個人用モード + `PRAEFORMA_LOCAL_STORAGE=postgres` の Node 版に `PRAEFORMA_NATIVE_URL=http://127.0.0.1:8890` を渡すと、
移したルートだけを C++ へ転送する (C++ は同じ Postgres を読み書きする)。
転送するルートの表は `server/src/lib/native-routes/` で、C++ 側にルートを足したら同じ PR で表も足す。
URL は loopback の http (ポート必須・パス無し) だけ受ける。C++ に繋がらなければ Node 版が自分で応える (届いたか分からない書き込みは 502)。

## Node 版との既知の差

- API のルートはすべて C++ にある。知らないパスは 404 (個人用モードの GET は `web/dist` の配信)。
- 知らないパスのうち、`use('*', …)` を持つルータの下 (例: `/api/projects/{pid}/scene-map/x`) は、Node 版では認証や `project_not_found` の検査が先に当たる。C++ は 404 を返す。
- 接続先 (`PRAEFORMA_DATABASE_URL`) が無いとき、Node 版の複数人モードは既定の接続先へ繋ぐ。C++ は繋がず `db: "down"` で起動する。
- `PRAEFORMA_PORT` が整数でないと起動しない (Node 版は NaN のまま起動して listen で落ちる)。
