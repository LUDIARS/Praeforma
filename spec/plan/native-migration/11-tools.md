# C++ 移行 段5: 一回限りのコマンドと契約

共通の決まりは [00-foundation.md](00-foundation.md)。Node 版の正本は `server/scripts/`。

## 移したコマンド

`praeforma-native` に引数を付けると、サーバを起動せずにコマンドだけを実行して終わる (`native/src/pf/cli/`)。環境変数と出力は Node 版と同じ。

| コマンド | Node 版 | 内容 |
|---|---|---|
| `praeforma-native migrate` | `npm run migrate -w server` | `server/migrations/NNN_*.sql` を番号順に当てる。記録は同じ `schema_migrations` なので、Node 版と交ぜて使ってよい |
| `praeforma-native db-init` | `npm run db:init -w server` | `PRAEFORMA_DB_ADMIN_URL` で role と database を作る |
| `praeforma-native snapshot --project … --url … [--dir …]` | `node server/scripts/pf-snapshot.ts …` | 設計データの写しを `.praeforma/` へ書き出す |

突き合わせは `native/tests/parity/cli-parity.mjs`。新しい DB・2 回目・記録だけを消した DB・飛ばす文と止まる文のある作り物の migration に両方を当て、
画面の出力・終了コード・`pg_dump` の表定義・権限・書いたファイルが同じことを見る。

## 分かったこと

- libpq は NOTICE (`… already exists, skipping`) を標準エラーに出す。node-postgres は捨てるので、C++ も捨てる (サーバの接続も同じ)。
- SQL の失敗の番号は `db::PgError::sqlstate()` で取る。migrate が飛ばすのは Node 版と同じ 6 つ。
- db-init の失敗の文言には SQL が入りうるので、番号だけを出す (Node 版と同じ)。
- Windows の `argv` と `getenv` は既定の文字コードなので、日本語のパスが壊れる。UTF-16 で読んで UTF-8 にする。

## Node 版との差

- migrate の失敗は、Node 版は例外の中身とスタックを、C++ 版は文言だけを出す。終了コードはどちらも 1。
- migrate が読む `migrations/` は、Node 版は作業フォルダの下、C++ 版はリポジトリの場所 (`PRAEFORMA_REPO_ROOT`、無ければ実行ファイルか作業フォルダから上) の `server/migrations/`。
- db-init の最後の案内は、それぞれの版の migrate を書く。

## 移さないもの

| もの | 理由 |
|---|---|
| `migrate:sqlite-to-postgres` | 切り替えの前に 1 回だけ使う。C++ 版は SQLite を読まない (native-migration.md §0 の 6) |
| `env:*`・`bootstrap.ts` (Infisical) | 複数人モードの環境変数の用意。C++ 版は環境変数をそのまま読む。複数人モードを使うときに、渡し方を決める (段6) |
| `build-server`・`augur-npm`・`verify-dompurify-lock` | Node 版と web のビルドのための道具。Node 版と一緒に無くなるか、web に残る |

## augur 契約 (D5)

移した関数の契約は、C++ では次の検査が確かめる。Node 版が動いている間は契約も要るので、`augur.contracts.json` から外すのは Node 版を消すとき。

| 契約 | C++ の検査 |
|---|---|
| C-1〜C-4 受入状態の要約 | `acceptance_summary_tests.cpp` |
| C-5 Confluence の要求 | `areas/09_references_tests.cpp` (URL)、転送を拒むことは `suites/09-references.mjs` |
| C-6 参照の project | `suites/09-references.mjs` (SQL が project で絞る) |
| C-11 Astra のモデル | `areas/03_concept_sheets_tests.cpp` |
| C-12〜C-14 管理イベント | `areas/08_management_tests.cpp` |
| C-17〜C-20 Notion 同期 | `areas/04_notion_sync_tests.cpp` |
| C-21 Unity のシーン要件 | `suites/07-anatomia.mjs` |
| C-22〜C-28 仕様修正タスク | `live_review_tests.cpp` |
| C-29 提出では反映しない | `write-parity.mjs` の「revision」 |

C-8 (`serverDirOf`) と C-9 (DOMPurify のロック) は Node だけのもの。C-10・C-15・C-16・C-30〜C-44 は web・Unity パッケージ・`libraries/` のもので、C++ へは移さない。
