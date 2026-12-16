# 個人用 Postgres 構成の確認

リポジトリのルートで実行する。Node は比較の基準と既存の転送に使う。検証用 DB は毎回新規作成し、ループバックでのみ待ち受ける。実データを移行しない。外部連携の設定がない隔離環境で実行する。

## Windows での確認手順（実機未確認）

1. x64 の VS 2022 開発者用 PowerShell、CMake 3.24 以上、Ninja、Git、Node 22 以上を用意する。OpenSSL 3、ICU（uc と i18n）、libpq の開発用ヘッダー・ライブラリと実行時 DLL は同じアーキテクチャで揃える。PostgreSQL はサーバーの initdb.exe と pg_ctl.exe も必要。サービスの起動や既存 DB への接続は不要。
2. OpenSSL、ICU、PostgreSQL の各インストール先をこのシェルの環境変数 OPENSSL_ROOT_DIR、ICU_ROOT、PostgreSQL_ROOT に設定する。例では各ルートの bin に DLL がある構成を想定。日本語と空白を含む作業ディレクトリでも実行する。管理者権限は使わない。
3. 以下を順に実行する。各コマンドの終了コードが 0 でなければその時点で失敗として記録する。依存の取得には既存の読み取り権限を使う。

```powershell
$pg = Join-Path $env:PostgreSQL_ROOT 'bin'
$env:Path = "$pg;$env:ICU_ROOT\bin;$env:OPENSSL_ROOT_DIR\bin;$env:Path"
git submodule update --init lib/lapilli
npm ci --include=dev
npm run build:web
cmake -S native -B build-win -G Ninja -DCMAKE_BUILD_TYPE=Release "-DOPENSSL_ROOT_DIR=$env:OPENSSL_ROOT_DIR" "-DICU_ROOT=$env:ICU_ROOT" "-DPostgreSQL_ROOT=$env:PostgreSQL_ROOT"
cmake --build build-win
ctest --test-dir build-win --output-on-failure
node native/tests/parity/local-parity.mjs --native build-win/praeforma-native.exe --pg-bindir "$pg"
node native/tests/parity/write-parity.mjs --native build-win/praeforma-native.exe --pg-bindir "$pg"
node native/tests/parity/generation-deadlines.mjs --native build-win/praeforma-native.exe --pg-bindir "$pg"
```

4. コミット、ツールと DLL の版、ctest 件数、各比較の差分と未実施項目を記録する。生成試験は模擬 CLI のみ。比較用サーバーは親シェルの PRAEFORMA_* と CONCORDIA_* を引き継がず、試験用設定で起動する。local-parity は日本語と空白を含む Git ルートと gitdir の参照先で更新順を検査する。Windows では一時フォルダー内の npm 形式の JS エントリを Node と Lapilli がそれぞれ解決する。Linux の ctest は Windows の探索規則を模擬する。MSVC でのコンパイル、DLL の読み込み、実際の子プロセス終了、Windows の DB 照合結果は実機で判定する。

## 30 秒と 120 秒の境界

通常の write-parity に加えて約 2 分かかる独立試験。Linux では次を使う。

```sh
node native/tests/parity/generation-deadlines.mjs --native build-native/praeforma-native
```

- 転送経由のマニュアル生成では、模擬 CLI を 36 秒待たせる。既存の Node 転送は 30 秒で 502 を返す。その時点で DB に文書がなくても後から保存される。再送せず既存の GET で同じ ID の版と提案を確認する。保存と監査は各 1 件。
- 同時に C++ 直通の仕様案生成で模擬 CLI に 150 秒待たせる。120 秒で 504、模擬 CLI の PID が既に存在しないこと（シグナル 0）、案の追加なしを確認する。その後の外部案が排他を通り、未処理断片の検査で拒否されることを確認する。2 要求に対し CLI 起動は合計 2 回。
- 502 の時点で結果は未確定。自動再送を避ける。マニュアルは ID と版を照合し、仕様案は対象断片と未確定案を確認する。最新の案だけでは元の要求を特定できないことがある。

この試験は現行挙動の確認であり、期限の変更は行わない。CLI は 1 回 120 秒でマニュアルの修正時には最大 2 回起動し、UX では外部照会も加わる。単に転送を 120 秒に延長しても解消しない。将来、要求 ID ごとの状態照会と重複抑止を設計する場合は、既存のプロジェクト権限で照会を制限し、再起動後も同じ ID で重複登録されないことを確認する。API・保存形式・転送の変更は別途判断する。

## 今回の対象外と次の条件

- プロジェクトとメンバーの作成・更新・削除の 6 ルートは既存 Node に残る。新規ルートと転送表を同時に変えられる段階で、認可、監査、競合、部分書き込みを Node の実測と突き合わせる。
- 移行計画 §0 の除外は維持する。段5 は複数人経路の承認、共有 PASETO の準備、隔離 DB での認可と 2 クライアントの WebSocket 試験が必要。
- 段6 の本番切り替えは別途承認を得る。個人データは人が Postgres への移行と切り戻しを確認する。旧 Node の削除は対象ルートの一致、複数人経路移行、実運用 1 週間の無障害確認と削除判断の後に行う。
