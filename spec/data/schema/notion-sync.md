# Notion 同期と Unity シーン紐付け

関連仕様は [PF-NOTION-SYNC](../../feature/notion-sync.md) および [PF-UNITY-EDITOR](../../feature/unity-editor-instructions.md)。
migration 030 と SQLite 初期化の両方に同じ制約を持たせる。

| テーブル | 主キー・一意性 | 保存内容 |
| --- | --- | --- |
| notion_sync_settings | project_id。data_source_id と team の組も一意 | データソース、チーム、定期実行の許可と設定者、同期状態、再開可能時刻 |
| notion_fragment_versions | project_id, page_id, edited_at | 観測した Notion 版、対応する Pf 断片、訂正元の断片。原文は既存の spec_fragments に保存 |
| notion_sync_outbox | project_id, data_source_id, entity_kind, entity_id | スプリント・構造化仕様・断片処理結果の送信内容、安定した出典印、Notion page ID、配送状態、配送済み payload |
| unity_scene_specs | project_id, scene_guid, spec_id | Unity のシーン asset GUID と最後に登録したパス、構造化仕様 ID |

Notion 由来の断片は `source=notion`、イベント ID は正規化した page ID と編集時刻のハッシュ。
版と新規断片を同一トランザクションに入れる。訂正で旧断片や既存の再構築履歴を変更しない。
受信結果と送信状態の読取りはプロジェクト ID で絞る。Unity シーン登録時は削除されていない仕様の所属を照合する。
資格情報は保存しない。配送予定に含まれる仕様や処理理由は Pf の仕様と同じ user データとして扱う。
