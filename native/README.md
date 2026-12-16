# Praeforma native (C++)

Node 版 `server/` の C++ 移植。計画と段の状態は [`spec/plan/native-migration.md`](../spec/plan/native-migration.md)。

個人用モード (`PRAEFORMA_LOCAL_MODE=1`) の、保存先が Postgres (`PRAEFORMA_LOCAL_STORAGE=postgres`) の構成だけを持つ
(SQLite は移さない。spec/plan/native-migration.md §0 の 6)。今あるもの:

- `GET /api/health` (Node 版と同じ JSON・キー順)
- ビルド済み `web/dist` の配信と SPA フォールバック
- 個人用モードの Origin 検査 (`local_origin_rejected` / `local_origin_required`)・CORS・キャッシュ無効化ヘッダ

- 読み取り API の一部 (段1): `/api/auth/me`、`/api/projects/{pid}` と members・domains・objects・layouts 一覧・transitions・specs (一覧・詳細)

DB の表を作るのは Node 版の migration (`npm run migrate -w server`、段6まで Node)。native は既にある Postgres を読む。
複数人モードと SQLite の構成では起動を止める (終了コード 2)。

## 依存

| 依存 | 用途 | 入手 |
|---|---|---|
| Portus `1ac5e49` (`cpp/`) | HTTP サーバ | FetchContent (commit 固定、main) |
| Lorica `cab4f12` | ハードニング・入力上限 | FetchContent (commit 固定、Lapilli native と同じ)。Portus の `find_package(Lorica)` も満たす |
| Lapilli `native` (`Lapilli::core`・`Lapilli::one_shot`) | JS と同じ JSON の出力・数値変換・文字列操作、生成 CLI の起動 | `lib/lapilli` サブモジュール (Node 側と同じ commit)。crypto・net は OFF |
| OpenSSL 3・libpq・ICU | — | システムのもの (`libssl-dev` / `libpq-dev` / `libicu-dev`)。突き合わせには PostgreSQL のサーバ (`initdb`・`pg_ctl`) も要る |

手元の checkout を使うときは `-DFETCHCONTENT_SOURCE_DIR_PORTUS=<Portus>` / `-DFETCHCONTENT_SOURCE_DIR_LORICA=<Lorica>`。

## ビルドとテスト

C++23 のコンパイラ (GCC 13 / Clang 18 で確認) と CMake 3.24 以上。

```sh
git submodule update --init lib/lapilli
cmake -S native -B build-native -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-native
ctest --test-dir build-native --output-on-failure

# Node 版との応答突き合わせ (npm ci と npm run build:web の後)。使い捨ての Postgres クラスタを立てて migration を当てる
node native/tests/parity/local-parity.mjs --native build-native/praeforma-native [--pg-bindir /usr/lib/postgresql/16/bin]
```

[Windows の確認手順と生成のタイムアウト試験](tests/parity/README.md) を参照。Windows 実機は未確認。

## 起動

```sh
PRAEFORMA_LOCAL_MODE=1 PRAEFORMA_LOCAL_STORAGE=postgres PRAEFORMA_DATABASE_URL=postgres://… PRAEFORMA_PORT=8890 build-native/praeforma-native
```

環境変数は Node 版と同じ (`PRAEFORMA_PORT`・`PRAEFORMA_PUBLIC_URL`・`PRAEFORMA_ALLOWED_ORIGINS`・`PRAEFORMA_LOCAL_STORAGE`・
`PRAEFORMA_DATABASE_URL`)。接続文字列はログに出さない。`PRAEFORMA_REPO_ROOT` で web/dist と `server/package.json` の基点を指定できる
(無ければ実行ファイルの場所と作業ディレクトリから上へ探す)。Excubitor の catalog はまだ Node 版を起動する。

### Node 版から転送する (移行中)

個人用モード + `PRAEFORMA_LOCAL_STORAGE=postgres` の Node 版に `PRAEFORMA_NATIVE_URL=http://127.0.0.1:8890` を渡すと、
移したルートを C++ へ転送する。管理イベントが有効な場合は GET のみ転送する (C++ は同じ Postgres を読む)。
転送するルートの表は `server/src/lib/native-forward.ts` の `NATIVE_ROUTES` で、C++ 側にルートを足したら同じ PR で表も足す。
URL は loopback の http (ポート必須・パス無し) だけ受ける。書き込みの代替実行は接続拒否の場合に限る。転送が 30 秒で 502 になっても、C++ で保存が完了することがある。

## Node 版との既知の差

- 移していないルートは C++ では 404。Node 版は Origin 無しの状態変更を、ルートに当たる前に 403 にする。
- OPTIONS (CORS の preflight) をまだ受けない。同一オリジン配信では使わない。
- `PRAEFORMA_PORT` が整数でないと起動しない (Node 版は NaN のまま起動して listen で落ちる)。
- クエリの同じキーが複数あると、C++ 直では最後の値を使う (Node 版は最初の値)。Node 経由では最初の値だけを渡すので一致する。
