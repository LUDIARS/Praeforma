# ローカルモード — 仕様書レビュー用の単体起動

Praeforma を **Postgres も Cernere も無しで** ローカル単体起動するモード。
用途は「仕様書(ドメイン/要件)のレビュー」。 認証・個人特定は不要なので持たない。

## 起動

### Cloudflare Tunnelから利用する

Pfは常に `127.0.0.1` で待ち受け、他サービスと同じ既存Cloudflare Tunnelから接続する。
LAN直接公開とWindows受信許可追加は行わない。
公開URLは `PRAEFORMA_PUBLIC_URL` にHTTPSの正確なOriginを設定する。
Viewerなど別Originから利用する場合は、配備側の `PRAEFORMA_ALLOWED_ORIGINS` に
追加許可するHTTPS Originをカンマ区切りで指定する。パス、wildcard、HTTP、空要素は許可しない。
Tunnelのルート・DNS・既存アクセス制御はExの管理APIで確認して適用する。
Tunnel開通まではExの画面リンクをloopbackのまま保持し、開通後に公開URLへ更新する。

Anatomia接続先は `PRAEFORMA_ANATOMIA_URL` の明示設定、またはExがcatalogから注入する
`ANATOMIA_URL` を使用する。プロジェクトの `anatomiaRepo` にはAnatomiaの登録IDを設定する。

普段の利用は Excubitor の `praeforma` を起動セットへ追加して起動する。
サービス定義とポートの正本はリポジトリ直下の `excubitor.catalog.yaml`。
Excubitor は本体フォルダで `build_command` (`npm run build`) により Web (`web/dist`) と
server (`server/dist/local.js`、esbuild で 1 本へ bundle) を事前コンパイルし、
`command` でその JS を node から直接起動する。常駐プロセスに tsx / npm を挟まない
(neco 2026-10-12、AIFormat RULE_TECH_STACK.md「常駐プロセスの起動形」)。tsx はテストと
一回限りの CLI (migrate など) だけで使う。ソース基準のパス (`skills/`、`web/dist/`) は
`server/src/lib/runtime-paths.ts` で dist 起動とソース直読みの両方から同じ位置に解決する。
ローカルモードの保存先は既定で本体の `.praeforma-local/praeforma.sqlite`。`PRAEFORMA_LOCAL_STORAGE=postgres` にすると `PRAEFORMA_DATABASE_URL` の Postgres を正本にする (spec/feature/postgres-primary.md)。
認証を省略するローカルモードの HTTP リスナーは `127.0.0.1` に限定する。
loopback 束縛は他ホストからの到達のみを塞ぐ。 browser は任意の web ページから
`127.0.0.1` へ到達できるため、Originは同一ポートのloopback (`127.0.0.1` / `localhost` /
`[::1]`) 、設定済みHTTPS公開URL、または `PRAEFORMA_ALLOWED_ORIGINS` に完全一致する
追加HTTPS Originに限定する。それ以外のOrigin付きリクエストは403で拒否する。
CORSは応答の読み取りしか制限しないため、cross-site form POST のようにOriginが付かない
状態変更要求も403で拒否する (GET / HEAD / OPTIONS 以外はOriginを必須とする)。
起動・再起動の確認は Concordia の testing claim / release で調整する。
以下はスクリプトの説明であり、運用時の直接起動には使用しない。

```sh
npm run local      # = build (web + server) → server/dist/local.js を LOCAL_MODE で起動 (port 8889)
# → http://localhost:8889/ を開く (UI も同一オリジンで配信、 ログイン不要)
```

`PRAEFORMA_LOCAL_DB` (既定 `.praeforma-local/praeforma.sqlite`) に SQLite で永続化。

### トップのプロジェクト一覧 (2026-09-29 neco 指示)

- 最近 git 更新があったプロジェクトを頭に並べる。リポジトリの置き場所 (`PRAEFORMA_GIT_REPOS_ROOT`、
  未設定なら Pf リポジトリの親ディレクトリ) の直下で、プロジェクト名 (なければ `anatomiaRepo`) と
  同名 (大文字小文字は区別しない) の git リポジトリを探す。時刻は HEAD の reflog の最後の更新
  (ブランチの切り替えは数えない) で、git は起動しない。1 分間は読み直さない。
  リポジトリが無い・読めないプロジェクトは、その後ろに Pf 上の更新順で並ぶ。
  置き場所を見るのはローカル動作か `PRAEFORMA_GIT_REPOS_ROOT` を明示したときだけ。
- 一覧は 50 件ずつ出し、「もっと見る」で続きを足す。検索・チームの絞り込みは全件にかけてから並べる。
- 各プロジェクトに git 更新日を添える。

## 仕組み (最小実装)

| 観点 | 通常 (本番) | ローカルモード |
|---|---|---|
| 永続化 | Postgres (`pg`) | **SQLite** (`better-sqlite3`)。 起動時に DDL を流す |
| スキーマ | `pgTable` (全テーブル) | Studio 最小サブセット 15 テーブルを `sqliteTable` で並行定義 (`db/sqlite-schema.ts`)。 各 schema ファイルが `SQLITE_STORAGE` 時に sqlite 版を pg 型へキャストして再エクスポート → **ルートは無改変** |
| 認証 | Cernere PASETO V4 | **バイパス**: 固定の匿名ローカルユーザ (`local-reviewer` / owner) を注入。 個人データ無し |
| ルート | 全部 | サブセット (projects/domains/objects/layouts/specs/assets/studio)。 references/feedback/acceptance (runs 系)/WS collab は非搭載。 acceptance/summary は run 0 件として載せる ([acceptance-summary.md](./acceptance-summary.md)) |
| フロント | Cernere popup login | `/api/health` が `localMode` を返したら token を自動セット → ログイン省略 |

`PRAEFORMA_LOCAL_MODE` 未設定なら **完全に従来通り** (Postgres + Cernere)。 本番パスは不変。

## SQLite 化したテーブル (15)

projects / project_members / domains / objects / object_attrs / assets / object_assets /
layouts / specs / spec_targets / spec_acceptance / code_graph_nodes / code_graph_edges /
code_graph_runs / audit_log。

型対応: `jsonb→text{json}` / `timestamptz→integer{timestamp_ms}` / `bigserial→integer
autoincrement` / `boolean→integer{boolean}`。

## 制限 (現フェーズ)

- レイアウトの空間配置 (layout_objects/cameras) も SQLite に置く。`GET /layouts/:id` は layout と配置とカメラを返す (cameras は 2026-12 に追加)。
- Studio の `suggest` は `claude -p`、 `anatomia-link` は MUSA(Thaleia) が必要 (未設定なら明示エラー)。
- 単一利用前提 (WS collab 無し)。
