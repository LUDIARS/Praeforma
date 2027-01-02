# 体験の流れと、仕様の原則

関連: [MONAD の画面](../feature/declared-frontend.md)。「場面 → 原則 → 仕様」のつながりを 4 つの表に置く。

- ux_journey_stages: 主キーは id。体験の流れの場面。プロジェクトの中の順は `ordinal` で、重ねない。
- spec_principles: 主キーは id。仕様の原則。`code` はプロジェクトの中で重ねない。
- spec_principle_grounds: 主キーは (principle_id, stage_id)。原則の根拠にした場面。
- spec_principle_follows: 主キーは (spec_id, principle_id)。仕様と原則の関係と、決めた時の版。

| 表 | 列 | 型 | 内容 |
|---|---|---|---|
| ux_journey_stages | name、phase、action、emotion、cause | text NOT NULL | 場面の名前、段階、すること、感じること、その理由 |
| | scene_ref | text NOT NULL | 出てくる画面の名前。自由な文字で、つながりは確かめない |
| | valence | integer NOT NULL、−5 から 5 | 感情のねらい |
| | observed | integer、−5 から 5 | 遊んだ人の実測。まだなら空 |
| spec_principles | title、statement、reason | text NOT NULL | 名前、決まり、訳 |
| | state | text NOT NULL | `draft` `adopted` `retired` |
| | adopted_by、adopted_at | text、timestamptz | 最後に採用した人と時刻 |
| spec_principle_follows | stance | text NOT NULL | `follows` `conflicts` |
| | spec_version、principle_revision | integer NOT NULL | 決めた時の版。今の版と違えば「見直しが要る」 |
| | decided_by、decided_at | text、timestamptz NOT NULL | 決めた人と時刻 |

- 場面か原則を消すと、根拠と関係の行も消える。仕様は消さない。
- `revision` は、直すたびに 1 つ増える。並べ替え、採用、引退では増えない。
- 監査には `ux.stage.*`、`principle.*`、`spec.principle.*` で残す。

migration: server/migrations/035_ux_journey_and_principles.sql (PostgreSQL)。読み書きするのは C++ 版だけで、Node 版と SQLite には無い。
