# Praeforma native (C++)

Node 版 `server/` の C++ 移植。計画と段の状態は [`spec/plan/native-migration.md`](../spec/plan/native-migration.md)。

段0の今は、個人用 SQLite モード (`PRAEFORMA_LOCAL_MODE=1`) の土台だけを持つ。

- `GET /api/health` (Node 版と同じ JSON・キー順)
- ビルド済み `web/dist` の配信と SPA フォールバック
- 個人用モードの Origin 検査 (`local_origin_rejected` / `local_origin_required`)・CORS・キャッシュ無効化ヘッダ

API はまだ移していない。DB の表を作るのも Node 版で、native は既にある SQLite を開けるか確かめるだけ。
複数人モード・Postgres では起動を止める (終了コード 2)。

## 依存

| 依存 | 用途 | 入手 |
|---|---|---|
| Portus `a3cf046` (`cpp/`) | HTTP サーバ | FetchContent (commit 固定)。Windows 以外でのビルド失敗を `cmake/patch-portus-sink.cmake` で直して使う |
| Lorica `8ca65b8` | ハードニング・入力上限 | FetchContent (commit 固定)。Portus の `find_package(Lorica)` も満たす |
| Lapilli `cpp/sqlite` | SQLite のラッパー | `lib/lapilli` サブモジュール (Node 側と同じ commit) |
| OpenSSL 3・SQLite3 | — | システムのもの (`libssl-dev` / `libsqlite3-dev`) |

手元の checkout を使うときは `-DFETCHCONTENT_SOURCE_DIR_PORTUS=<Portus>` / `-DFETCHCONTENT_SOURCE_DIR_LORICA=<Lorica>`。

## ビルドとテスト

C++23 のコンパイラ (GCC 13 / Clang 18 で確認) と CMake 3.24 以上。

```sh
git submodule update --init lib/lapilli
cmake -S native -B build-native -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-native
ctest --test-dir build-native --output-on-failure

# Node 版との応答突き合わせ (npm ci と npm run build:web の後)
node native/tests/parity/local-parity.mjs --native build-native/praeforma-native
```

Windows は未確認 (SQLite3 の入手方法を決めていない)。

## 起動

```sh
PRAEFORMA_LOCAL_MODE=1 PRAEFORMA_PORT=8890 PRAEFORMA_LOCAL_DB=.praeforma-local/praeforma.sqlite build-native/praeforma-native
```

環境変数は Node 版と同じ (`PRAEFORMA_PORT`・`PRAEFORMA_PUBLIC_URL`・`PRAEFORMA_ALLOWED_ORIGINS`・`PRAEFORMA_LOCAL_DB`・
`PRAEFORMA_LOCAL_STORAGE`)。`PRAEFORMA_REPO_ROOT` で web/dist と `server/package.json` の基点を指定できる
(無ければ実行ファイルの場所と作業ディレクトリから上へ探す)。Excubitor の catalog はまだ Node 版を起動する。

## Node 版との既知の差 (段0)

- 移していないルートは C++ では 404。Node 版は Origin 無しの状態変更を、ルートに当たる前に 403 にする。
- OPTIONS (CORS の preflight) をまだ受けない。同一オリジン配信では使わない。
- `PRAEFORMA_PORT` が整数でないと起動しない (Node 版は NaN のまま起動して listen で落ちる)。
