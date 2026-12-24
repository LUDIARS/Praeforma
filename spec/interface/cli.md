---
title: コマンドの API
type: interface
service: praeforma
domain: native-server
status: current
---

# コマンドの API

`praeforma-native` に引数を付けると、サーバを起動せずに、一つの仕事だけをして終わる。使うのは人と配備の手順である。
Node 版のコマンドとの対応は [11-tools.md](../plan/native-migration/11-tools.md) にある。実装は `native/src/pf/cli/`。

- 終了コードは、成功が 0、失敗が 1、知らないコマンドが 2。失敗の理由は標準エラーに出す。
- 接続先と証明は環境変数で渡し、出力に出さない。知らない引数は失敗にする。
- どれも応答の期限を持たない一回限りの仕事で、終わりは終了コードで分かる。答え方は `単発` とする。
  `cli.snapshot.write` だけは、相手の応答を 30 秒まで待つ。

## cli.database.initialize

| 項目 | 内容 |
|---|---|
| 目的 | 配備する人が、role と database を作る |
| 口 | `praeforma-native db-init` |
| 認可 | `PRAEFORMA_DB_ADMIN_URL` の接続が持つ、role と database を作る権限 |
| 副作用 | 無ければ role と database を作り、権限を付ける。既にある role の password は変えない |
| 使う相手 | `cli` |

要求は環境変数だけで、`PRAEFORMA_DB_ADMIN_URL` (必須) と `PRAEFORMA_DATABASE_URL` (作る role、password、database を読む)。
role と database の名前は `^[a-z_][a-z0-9_]*$` に限る。

| 入力・状況 | 期待結果 |
|---|---|
| 二度実行する | 二度目も 0。既にあると表示する |
| 管理の接続先が無い | 1。何も作らない |

## cli.database.migrate

| 項目 | 内容 |
|---|---|
| 目的 | 配備する人が、表を作るか、新しい形にする |
| 口 | `praeforma-native migrate` |
| 認可 | `PRAEFORMA_DATABASE_URL` の接続の権限 |
| 副作用 | `server/migrations/*.sql` のうち、まだ当てていない物を名前の順に当て、`schema_migrations` に記録する |
| 使う相手 | `cli` |

`PRAEFORMA_DATABASE_URL` が無ければ、手元の開発用の接続先を使う。途中で失敗すると、そのファイルは記録されず、
先に通った文は残る。原因を直して、もう一度実行する。

| 入力・状況 | 期待結果 |
|---|---|
| すべて当ててある | 0。何も変わらない |
| 途中の文が失敗する | 1。そのファイルは記録されない |

## cli.snapshot.write

| 項目 | 内容 |
|---|---|
| 目的 | 設計データの写しを、作業ツリーの `.praeforma/` へ書き出す |
| 口 | `praeforma-native snapshot --project <pid> --url <Praeforma の URL> [--dir <作業ツリー>]` |
| 認可 | [`branch-snapshot.read`](integrations.md#branch-snapshotread) と同じ。複数人モードでは `PRAEFORMA_TOKEN` で証明を渡す |
| 副作用 | `.praeforma/` の下のファイルを書き、前の一覧にあって今は無い物を消す。それより外には触らない |
| 使う相手 | `cli` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `--project` | 文字列 | 必須 | 英数字、`_`、`-` の 1〜64 字 |
| `--url` | URL | 必須 | `http` か `https`。`?` と `#` は付けない |
| `--dir` | path | 任意 | 既定は今のフォルダ |

成功すると、`{ written: 文字列[], removed: 文字列[] }` を標準出力に一行で出す。

| 入力・状況 | 期待結果 |
|---|---|
| 相手が 403 を返す | 1。ファイルは変わらない |
| 応答の path が `.praeforma/` の外を指す | 1。書かない |

## まだ無いコマンド

`praeforma` という名前の CLI (project や仕様の一覧、受け入れの実行、写しの復元など) は、以前に設計したが実装していない。
作るときは、この文書に一つずつ節を足す。呼ぶ先の API は [一覧](README.md) にある。
