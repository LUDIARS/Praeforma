# チェーンの台帳

プロトコル: AIFormat の `protocol/stateful-process-chain.md`。使う API: [spec/interface/README.md](../interface/README.md) の答え方が「チェーン」の物。

受け付けた要求と、その封筒の最後の姿を、Praeforma の再起動をまたいで残す。残すのは、再起動の後に「途中で止まった」と答え、
同じ要求を二度動かさないためである。続きから再開はしない。

- service_chains: 主キーは (caller, chain, call)。受け付けた要求 1 つに 1 行。

| 列 | 型 | 内容 |
|---|---|---|
| caller | text NOT NULL | 呼び出し元のサービス。画面なら `browser` |
| chain | text NOT NULL | チェーンの番号 |
| call | text NOT NULL | 呼び出しの単位 (`1.2` など) |
| operation | integer NOT NULL | 操作の番号 |
| seq | bigint NOT NULL、1 以上 | 残した姿の番号。小さい番号で上書きしない |
| record | text NOT NULL | JSON。利用者、要求の hash、期限、全単位の状態と結果。要求の中身そのものは入らない |
| keep_until_ms | bigint NOT NULL | 消してよい時刻 (UNIX エポックのミリ秒)。終わった時刻か完了の期限の、24 時間後 |
| updated_at | timestamptz NOT NULL | 最後に書いた時刻 |

- 封筒は、この表に書き終えた所までしか相手に送らない。書けない間は送らずにやり直す。
- 起動時に、受付を始める前に全部の行を読む。途中だったものは `failed` (`interrupted`) で終えて書き直す。
- `keep_until_ms` を過ぎた行は、起動時に消す。動いている間は、保持が終わった行を一つずつ消す。
- 読めない行と、もう無い操作の行は、記録に残して飛ばす。期限が来たら消える。
- 仕様や案の正本ではない。消しても、保存済みの案と仕様は変わらない。

migration: server/migrations/033_service_chains.sql (PostgreSQL)。書くのは C++ 版 (`native/src/pf/chain/ledger.cpp`) だけで、
Node 版と SQLite には無い。使うのは、サービス間の接続で書き込みを受ける設定 ([service-link.md](../interface/service-link.md#待受)) のときだけ。
