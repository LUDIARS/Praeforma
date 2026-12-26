# 送り終えていない委託

関連: [Concordia への道](../interface/integrations.md#concordia-への道)、依頼の記録は [cc_links](../data/schema/screen-flow.md#cc_links--concordia-接続記録)。

サービス間の接続で Concordia に頼んだ仕事のうち、委託の番号をまだ受け取っていない物を置く。Concordia が受け付けた後に Praeforma が落ちても、
同じ要求を送り直して番号を取り戻すために使う。

- cc_submissions: 主キーは link_id。依頼の記録 (`cc_links`) 1 行に、多くて 1 行。

| 列 | 型 | 内容 |
|---|---|---|
| link_id | text NOT NULL | `cc_links.id`。記録を消すと一緒に消える |
| requested_by | text NOT NULL | 頼んだ利用者。番号が分かったときの監査に書く |
| projects | text NOT NULL | Concordia の登録を探す名前の JSON の配列。前から順に試す |
| title、body、reference | text NOT NULL | 送った中身。同じ番号で違う中身を送ると断られるので、そのまま残す |
| created_at | timestamptz NOT NULL | 頼んだ時刻 |

- `cc_links` の行と一つの transaction で、送る前に書く。その間、`cc_links.cc_id` には要求の番号 (`cc-link:<id>`) を入れておく。
- 番号が分かったら、`cc_links.cc_id` を書き換え、この行を消す。24 時間たっても分からなければ、記録を `failed` にしてこの行を消す。
- 作られなかったと分かっている依頼は、`cc_links` の行ごと消す。

migration: server/migrations/034_cc_submissions.sql (PostgreSQL)。使うのは C++ 版の、委託をサービス間の接続で送る設定のときだけ。
Node 版と SQLite には無い。
