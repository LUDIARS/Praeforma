---
title: Praeforma の API の一覧
type: interface
service: praeforma
domain: native-server
status: current
---

# Praeforma の API の一覧

Praeforma の外から呼ばれる口のすべてを載せる。書き方は
[API 定義書フォーマット](https://github.com/LUDIARS/AIFormat/blob/main/FORMAT_API.md) に従う。
どの API にも当てはまる認証、エラー、ページの決まりは [共通の決まり](api/README.md) に、Praeforma から外へ送る知らせは
[外へ送る知らせ](integrations.md#外へ送る知らせ) にある。
ほかのサービスがサービス間の接続で呼ぶための 12 の操作は [ほかのサービスから呼ぶ API](service-link.md) に載せ、下の数には入れない。
MONAD の画面が使う 4 つの口 (`/ui/v1/…`) と、その上の 19 の操作は [画面の口](declared-frontend.md) に載せ、これも下の数には入れない。

- 全部で 187。HTTP が 183、WebSocket が 1、コマンドが 3。そのうち `チェーン` が 25。
- HTTP の経路は、C++ 版の実行ファイルが登録する経路の表 (93768cf) と、過不足なく照らし合わせた。
- 口の `…` は `/api/projects/{pid}` を指す。`{…}` は path の変数。
- `チェーン` は、[ステートフルプロセスチェーン](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md)
  に載せる計画で、まだ動いていない。「口」の列は、今動いている口を示す。
- `waitMs` と `timeoutMs` は宣言で、計った値ではない。
- 使う相手の `Ac` は Actio、`Cc` は Concordia、`Au` は Augur。「見つからなかった」は、手元で読めるリポに呼び出しが
  無かったことを示し、使われていないことの証明ではない。
- 個人用モードでは、登録の無い path への `GET` に `web/dist` の画面を返す。これは API に数えない。

## 断片・スプリント・体系の組み立て

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`spec.structure.compose`](spec-structure.md#specstructurecompose) | `POST …/spec-versions/reconstructions` | チェーン (運び方は未確定) | 1000 / 450000 | あり | `browser`、`Cc` |
| [`spec.proposal.register`](spec-structure.md#specproposalregister) | `POST …/spec-versions/reconstructions/external` | 単発 | 1000 / - | あり | `cli` |
| [`spec.proposal.read`](spec-structure.md#specproposalread) | `GET …/spec-versions/reconstructions` | 単発 | 1000 / - | なし | `browser`、`Cc` |
| [`spec.proposal.item.read`](spec-structure.md#specproposalitemread) | `GET …/spec-versions/reconstructions/{rid}` | 単発 | 1000 / - | なし | まだ無い |
| [`spec.proposal.confirm`](spec-structure.md#specproposalconfirm) | `POST …/spec-versions/reconstructions/{rid}/confirm` | 単発 | 1000 / - | あり | `browser` |
| [`spec.proposal.decide`](spec-structure.md#specproposaldecide) | `POST …/spec-versions/reconstructions/{rid}/decide` | 単発 | 1000 / - | あり | `browser`、`Cc` |
| [`spec.version.list`](spec-structure.md#specversionlist) | `GET …/spec-versions` | 単発 | 1000 / - | なし | `browser` |
| [`spec.release.create`](spec-structure.md#specreleasecreate) | `POST …/spec-versions/releases` | 単発 | 1000 / - | あり | `browser` |
| [`spec.fragment.list`](spec-structure.md#specfragmentlist) | `GET …/spec-fragments` | 単発 | 1000 / - | なし | `browser`、`Cc` |
| [`spec.fragment.counts`](spec-structure.md#specfragmentcounts) | `GET …/spec-fragments/counts` | 単発 | 1000 / - | なし | `browser` |
| [`spec.fragment.cleanup.read`](spec-structure.md#specfragmentcleanupread) | `GET …/spec-fragments/cleanup-todo` | 単発 | 1000 / - | なし | `browser` |
| [`spec.fragment.create`](spec-structure.md#specfragmentcreate) | `POST …/spec-fragments` | 単発 | 1000 / - | あり | `browser`、`Cc`、Unity の拡張 |
| [`spec.fragment.implementation.update`](spec-structure.md#specfragmentimplementationupdate) | `PATCH …/spec-fragments/{fid}/implementation` | 単発 | 1000 / - | あり | `browser` |
| [`spec.sprint.list`](spec-structure.md#specsprintlist) | `GET …/spec-sprints` | 単発 | 1000 / - | なし | `browser` |
| [`spec.sprint.read`](spec-structure.md#specsprintread) | `GET …/spec-sprints/{sid}` | 単発 | 1000 / - | なし | `browser` |
| [`spec.sprint.unassigned.list`](spec-structure.md#specsprintunassignedlist) | `GET …/spec-sprints/unassigned` | 単発 | 1000 / - | なし | `browser` |
| [`spec.sprint.create`](spec-structure.md#specsprintcreate) | `POST …/spec-sprints` | 単発 | 1000 / - | あり | `browser` |
| [`spec.sprint.fragment.add`](spec-structure.md#specsprintfragmentadd) | `POST …/spec-sprints/{sid}/fragments` | 単発 | 1000 / - | あり | `browser` |
| [`spec.sprint.fragment.remove`](spec-structure.md#specsprintfragmentremove) | `DELETE …/spec-sprints/{sid}/fragments/{fid}` | 単発 | 1000 / - | あり | `browser` |

## 仕様・ドメイン・オブジェクト

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`spec.list`](specs-domains.md#speclist) | `GET …/specs` | 単発 | 1000 / - | なし | `browser`、`Ac`、Unity の拡張 |
| [`spec.read`](specs-domains.md#specread) | `GET …/specs/{sid}` | 単発 | 1000 / - | なし | `Ac` |
| [`spec.create`](specs-domains.md#speccreate) | `POST …/specs` | 単発 | 1000 / - | あり | `browser` |
| [`spec.update`](specs-domains.md#specupdate) | `PATCH …/specs/{sid}` | 単発 | 1000 / - | あり | `browser` |
| [`spec.delete`](specs-domains.md#specdelete) | `DELETE …/specs/{sid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`spec.target.replace`](specs-domains.md#spectargetreplace) | `PUT …/specs/{sid}/targets` | 単発 | 1000 / - | あり | 見つからなかった |
| [`spec.acceptance.replace`](specs-domains.md#specacceptancereplace) | `PUT …/specs/{sid}/acceptance` | 単発 | 1000 / - | あり | 見つからなかった |
| [`domain.list`](specs-domains.md#domainlist) | `GET …/domains` | 単発 | 1000 / - | なし | `browser` |
| [`domain.read`](specs-domains.md#domainread) | `GET …/domains/{did}` | 単発 | 1000 / - | なし | 見つからなかった |
| [`domain.create`](specs-domains.md#domaincreate) | `POST …/domains` | 単発 | 1000 / - | あり | `browser` |
| [`domain.update`](specs-domains.md#domainupdate) | `PATCH …/domains/{did}` | 単発 | 1000 / - | あり | `browser` |
| [`domain.delete`](specs-domains.md#domaindelete) | `DELETE …/domains/{did}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`domain.definition.list`](specs-domains.md#domaindefinitionlist) | `GET …/domain-definitions` | 単発 | 1000 / - | なし | `browser` |
| [`domain.definition.update`](specs-domains.md#domaindefinitionupdate) | `PUT …/domain-definitions/{did}` | チェーン (運び方は未確定) | 1000 / 315000 | あり | `browser` |
| [`domain.membership.add`](specs-domains.md#domainmembershipadd) | `POST …/domain-definitions/{did}/business-domains` | 単発 | 1000 / - | あり | `browser` |
| [`domain.membership.add-one`](specs-domains.md#domainmembershipadd-one) | `POST …/domain-definitions/{did}/business-domains/{bid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`domain.requirement.update`](specs-domains.md#domainrequirementupdate) | `PUT …/domain-definitions/{did}/requirements/{sid}` | 単発 | 1000 / - | あり | `browser` |
| [`domain.proposal.material.read`](specs-domains.md#domainproposalmaterialread) | `GET …/domain-proposals` | チェーン (運び方は未確定) | 1000 / 310000 | なし | `browser` |
| [`domain.proposal.compose`](specs-domains.md#domainproposalcompose) | `POST …/domain-proposals` | チェーン (運び方は未確定) | 1000 / 435000 | なし | `browser` |
| [`anatomia.domain.list`](specs-domains.md#anatomiadomainlist) | `GET …/anatomia/domains` | チェーン (運び方は未確定) | 1000 / 310000 | なし | `browser` |
| [`anatomia.domain.match`](specs-domains.md#anatomiadomainmatch) | `POST …/anatomia/match` | チェーン (運び方は未確定) | 1000 / 315000 | あり | `browser` |
| [`anatomia.scene.list`](specs-domains.md#anatomiascenelist) | `GET …/anatomia/scene-proposals` | チェーン (運び方は未確定) | 1000 / 310000 | なし | `browser` |
| [`object.list`](specs-domains.md#objectlist) | `GET …/objects` | 単発 | 1000 / - | なし | `browser` |
| [`object.read`](specs-domains.md#objectread) | `GET …/objects/{oid}` | 単発 | 1000 / - | なし | 見つからなかった |
| [`object.create`](specs-domains.md#objectcreate) | `POST …/objects` | 単発 | 1000 / - | あり | `browser` |
| [`object.update`](specs-domains.md#objectupdate) | `PATCH …/objects/{oid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`object.delete`](specs-domains.md#objectdelete) | `DELETE …/objects/{oid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`object.attribute.replace`](specs-domains.md#objectattributereplace) | `PUT …/objects/{oid}/attrs` | 単発 | 1000 / - | あり | 見つからなかった |

## シーン・画面の編集・遷移

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`layout.list`](scenes.md#layoutlist) | `GET …/layouts` | 単発 | 1000 / - | なし | `browser`、Unity の拡張 |
| [`layout.read`](scenes.md#layoutread) | `GET …/layouts/{lid}` | 単発 | 1000 / - | なし | `browser` |
| [`layout.create`](scenes.md#layoutcreate) | `POST …/layouts` | 単発 | 1000 / - | あり | `browser` |
| [`layout.update`](scenes.md#layoutupdate) | `PATCH …/layouts/{lid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`layout.delete`](scenes.md#layoutdelete) | `DELETE …/layouts/{lid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`layout.placement.replace`](scenes.md#layoutplacementreplace) | `PUT …/layouts/{lid}/objects` | 単発 | 1000 / - | あり | `browser` |
| [`layout.camera.create`](scenes.md#layoutcameracreate) | `POST …/layouts/{lid}/cameras` | 単発 | 1000 / - | あり | 見つからなかった |
| [`layout.camera.update`](scenes.md#layoutcameraupdate) | `PATCH …/layouts/{lid}/cameras/{cid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`layout.camera.delete`](scenes.md#layoutcameradelete) | `DELETE …/layouts/{lid}/cameras/{cid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`layout.widget.create`](scenes.md#layoutwidgetcreate) | `POST …/layouts/{lid}/widgets` | 単発 | 1000 / - | あり | `browser` |
| [`scene.document.read`](scenes.md#scenedocumentread) | `GET …/layouts/{lid}/scene-editor` | 単発 | 1000 / - | なし | `browser` |
| [`scene.document.save`](scenes.md#scenedocumentsave) | `PUT …/layouts/{lid}/scene-editor` | 単発 | 1000 / - | あり | `browser` |
| [`scene.part.list`](scenes.md#scenepartlist) | `GET …/layouts/{lid}/scene-editor/required-parts` | 単発 | 1000 / - | なし | `browser` |
| [`scene.part.suggest`](scenes.md#scenepartsuggest) | `POST …/layouts/{lid}/scene-editor/suggest-parts` | チェーン (運び方は未確定) | 1000 / 135000 | なし | `browser` |
| [`scene.image.analyze`](scenes.md#sceneimageanalyze) | `POST …/layouts/{lid}/scene-editor/analyze` | チェーン (運び方は未確定) | 1000 / 130000 | なし | `browser` |
| [`scene.map.read`](scenes.md#scenemapread) | `GET …/scene-map` | 単発 | 1000 / - | なし | `browser` |
| [`scene.map.position.update`](scenes.md#scenemappositionupdate) | `PUT …/scene-map/positions` | 単発 | 1000 / - | あり | `browser` |
| [`scene.capture.read`](scenes.md#scenecaptureread) | `GET …/scene-map/scenes/{lid}/capture` | 単発 | 1000 / - | なし | `browser` |
| [`transition.list`](scenes.md#transitionlist) | `GET …/transitions` | 単発 | 1000 / - | なし | `browser` |
| [`transition.read`](scenes.md#transitionread) | `GET …/transitions/{tid}` | 単発 | 1000 / - | なし | 見つからなかった |
| [`transition.create`](scenes.md#transitioncreate) | `POST …/transitions` | 単発 | 1000 / - | あり | `browser` |
| [`transition.update`](scenes.md#transitionupdate) | `PATCH …/transitions/{tid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`transition.delete`](scenes.md#transitiondelete) | `DELETE …/transitions/{tid}` | 単発 | 1000 / - | あり | `browser` |
| [`unity.scene.spec.list`](scenes.md#unityscenespeclist) | `GET …/unity-scene-specs/{guid}` | 単発 | 1000 / - | なし | Unity の拡張 |
| [`unity.scene.spec.bind`](scenes.md#unityscenespecbind) | `PUT …/unity-scene-specs/{guid}/{specId}` | 単発 | 1000 / - | あり | Unity の拡張 |
| [`unity.scene.spec.unbind`](scenes.md#unityscenespecunbind) | `DELETE …/unity-scene-specs/{guid}/{specId}` | 単発 | 1000 / - | あり | Unity の拡張 |

## UX 設計・制約・ビジュアル

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`ux.boundary.analyze`](ux-design.md#uxboundaryanalyze) | `POST …/ux-design/scenarios/{scenarioId}/analysis` | チェーン (運び方は未確定) | 1000 / 445000 | あり | `browser` |
| [`ux.canvas.image.analyze`](ux-design.md#uxcanvasimageanalyze) | `POST …/ux-design/scenarios/{scenarioId}/canvas/image-analysis` | チェーン (運び方は未確定) | 1000 / 145000 | あり | `browser` |
| [`ux.evidence.anatomia.capture`](ux-design.md#uxevidenceanatomiacapture) | `POST …/ux-design/scenarios/{scenarioId}/proposals/{proposalId}/anatomia-evidence` | チェーン (運び方は未確定) | 1000 / 320000 | あり | `browser` |
| [`ux.scenario.list`](ux-design.md#uxscenariolist) | `GET …/ux-design/scenarios` | 単発 | 1000 / - | なし | `browser` |
| [`ux.scenario.create`](ux-design.md#uxscenariocreate) | `POST …/ux-design/scenarios` | 単発 | 1000 / - | あり | `browser` |
| [`ux.scenario.update`](ux-design.md#uxscenarioupdate) | `PATCH …/ux-design/scenarios/{scenarioId}` | 単発 | 1000 / - | あり | `browser` |
| [`ux.workspace.read`](ux-design.md#uxworkspaceread) | `GET …/ux-design/scenarios/{scenarioId}/workspace` | 単発 | 1000 / - | なし | `browser`、`Au` |
| [`ux.use-case.create`](ux-design.md#uxuse-casecreate) | `POST …/ux-design/scenarios/{scenarioId}/use-cases` | 単発 | 1000 / - | あり | `browser` |
| [`ux.use-case.update`](ux-design.md#uxuse-caseupdate) | `PATCH …/ux-design/scenarios/{scenarioId}/use-cases/{useCaseId}` | 単発 | 1000 / - | あり | `browser` |
| [`ux.canvas.replace`](ux-design.md#uxcanvasreplace) | `PUT …/ux-design/scenarios/{scenarioId}/canvas` | 単発 | 1000 / - | あり | `browser` |
| [`ux.canvas.image.apply`](ux-design.md#uxcanvasimageapply) | `POST …/ux-design/scenarios/{scenarioId}/canvas/image-analysis/{analysisId}/apply` | 単発 | 1000 / - | あり | `browser` |
| [`ux.boundary.decide`](ux-design.md#uxboundarydecide) | `POST …/ux-design/scenarios/{scenarioId}/proposals/{proposalId}/decisions` | 単発 | 1000 / - | あり | `browser` |
| [`ux.evidence.create`](ux-design.md#uxevidencecreate) | `POST …/ux-design/scenarios/{scenarioId}/evidence` | 単発 | 1000 / - | あり | `browser`、`Au` |
| [`ux.definition.todo.list`](ux-design.md#uxdefinitiontodolist) | `GET …/ux-design/definition-todos` | 単発 | 1000 / - | なし | `browser` |
| [`ux.goal.read`](ux-design.md#uxgoalread) | `GET …/ux-goal` | 単発 | 1000 / - | なし | `browser`、`Cc` |
| [`ux.goal.update`](ux-design.md#uxgoalupdate) | `PUT …/ux-goal` | 単発 | 1000 / - | あり | `browser` |
| [`data.design.read`](ux-design.md#datadesignread) | `GET …/data-design` | 単発 | 1000 / - | なし | `browser` |
| [`data.design.replace`](ux-design.md#datadesignreplace) | `PUT …/data-design` | 単発 | 1000 / - | あり | `browser` |
| [`project.constraint.list`](ux-design.md#projectconstraintlist) | `GET …/constraints` | 単発 | 1000 / - | なし | `browser` |
| [`project.constraint.create`](ux-design.md#projectconstraintcreate) | `POST …/constraints` | 単発 | 1000 / - | あり | `browser` |
| [`project.constraint.update`](ux-design.md#projectconstraintupdate) | `PUT …/constraints/{id}` | 単発 | 1000 / - | あり | `browser` |
| [`project.constraint.delete`](ux-design.md#projectconstraintdelete) | `DELETE …/constraints/{id}` | 単発 | 1000 / - | あり | `browser` |
| [`project.visual.list`](ux-design.md#projectvisuallist) | `GET …/visuals` | 単発 | 1000 / - | なし | `browser` |
| [`project.visual.read`](ux-design.md#projectvisualread) | `GET …/visuals/{id}` | 単発 | 1000 / - | なし | `browser` |
| [`project.visual.create`](ux-design.md#projectvisualcreate) | `POST …/visuals` | 単発 | 1000 / - | あり | `browser` |
| [`project.visual.update`](ux-design.md#projectvisualupdate) | `PUT …/visuals/{id}` | 単発 | 1000 / - | あり | `browser` |
| [`project.visual.delete`](ux-design.md#projectvisualdelete) | `DELETE …/visuals/{id}` | 単発 | 1000 / - | あり | `browser` |

## 企画概要書・機能説明書

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`concept-sheet.list`](documents.md#concept-sheetlist) | `GET …/concept-sheets` | 単発 | 1000 / - | なし | `browser` |
| [`concept-sheet.read`](documents.md#concept-sheetread) | `GET …/concept-sheets/{id}` | 単発 | 1000 / - | なし | `browser` |
| [`concept-sheet.version.read`](documents.md#concept-sheetversionread) | `GET …/concept-sheets/{id}/versions/{rv}` | 単発 | 1000 / - | なし | `browser` |
| [`concept-sheet.generate`](documents.md#concept-sheetgenerate) | `POST …/concept-sheets/generate` | チェーン (運び方は未確定) | 1000 / 2430000 | あり | `browser` |
| [`concept-sheet.generation.read`](documents.md#concept-sheetgenerationread) | `GET …/concept-sheets/generation` | 単発 | 1000 / - | なし | `browser` |
| [`concept-sheet.auto-update.set`](documents.md#concept-sheetauto-updateset) | `PUT …/concept-sheets/{id}/auto-update` | 単発 | 1000 / - | あり | `browser` |
| [`concept-sheet.delete`](documents.md#concept-sheetdelete) | `DELETE …/concept-sheets/{id}` | 単発 | 1000 / - | あり | `browser` |
| [`manual.list`](documents.md#manuallist) | `GET …/manuals` | 単発 | 1000 / - | なし | `browser` |
| [`manual.source.list`](documents.md#manualsourcelist) | `GET …/manuals/sources` | 単発 | 1000 / - | なし | `browser` |
| [`manual.read`](documents.md#manualread) | `GET …/manuals/{id}` | 単発 | 1000 / - | なし | `browser` |
| [`manual.generate`](documents.md#manualgenerate) | `POST …/manuals/generate` | チェーン (運び方は未確定) | 1000 / 270000 | あり | `browser` |
| [`manual.save`](documents.md#manualsave) | `PUT …/manuals/{id}` | 単発 | 1000 / - | あり | `browser` |

## 要件の提案・関連処理グラフ・会話

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`studio.material.ingest`](studio.md#studiomaterialingest) | `POST …/studio/ingest` | チェーン (運び方は未確定) | 1000 / 140000 | なし | `browser` |
| [`studio.requirement.suggest`](studio.md#studiorequirementsuggest) | `POST …/studio/suggest` | チェーン (運び方は未確定) | 1000 / 140000 | なし | `browser` |
| [`studio.graph.link`](studio.md#studiographlink) | `POST …/studio/anatomia-link` | チェーン (運び方は未確定) | 1000 / 330000 | あり | `browser` |
| [`studio.graph.read`](studio.md#studiographread) | `GET …/studio/graph` | 単発 | 1000 / - | なし | `browser` |
| [`studio.node.create`](studio.md#studionodecreate) | `POST …/studio/graph/nodes` | 単発 | 1000 / - | あり | 見つからなかった |
| [`studio.node.update`](studio.md#studionodeupdate) | `PATCH …/studio/graph/nodes/{nid}` | 単発 | 1000 / - | あり | `browser` |
| [`studio.node.delete`](studio.md#studionodedelete) | `DELETE …/studio/graph/nodes/{nid}` | 単発 | 1000 / - | あり | `browser` |
| [`studio.edge.create`](studio.md#studioedgecreate) | `POST …/studio/graph/edges` | 単発 | 1000 / - | あり | 見つからなかった |
| [`studio.edge.delete`](studio.md#studioedgedelete) | `DELETE …/studio/graph/edges/{eid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`conversation.read`](studio.md#conversationread) | `GET …/conversations` | 単発 | 1000 / - | なし | `browser` |
| [`conversation.start`](studio.md#conversationstart) | `POST …/conversations` | チェーン (運び方は未確定) | 1000 / 160000 | あり | `browser` |
| [`conversation.message.send`](studio.md#conversationmessagesend) | `POST …/conversations/{cid}/messages` | チェーン (運び方は未確定) | 1000 / 160000 | あり | `browser` |
| [`conversation.proposal.apply`](studio.md#conversationproposalapply) | `POST …/conversations/{cid}/messages/{mid}/apply` | 単発 | 1000 / - | あり | `browser` |

## 受け入れ・仕様修正タスク・重ね表示・書き出し

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`acceptance.summary.read`](reviews.md#acceptancesummaryread) | `GET …/acceptance/summary` | 単発 | 1000 / - | なし | 見つからなかった (要件では Breviarium) |
| [`acceptance.run.list`](reviews.md#acceptancerunlist) | `GET …/acceptance/runs` | 単発 | 1000 / - | なし | 見つからなかった |
| [`acceptance.run.read`](reviews.md#acceptancerunread) | `GET …/acceptance/runs/{rid}` | 単発 | 1000 / - | なし | 見つからなかった |
| [`acceptance.run.start`](reviews.md#acceptancerunstart) | `POST …/acceptance/runs` | 単発 | 1000 / - | あり | 見つからなかった |
| [`acceptance.result.record`](reviews.md#acceptanceresultrecord) | `POST …/acceptance/runs/{rid}/results` | 単発 | 1000 / - | あり | 見つからなかった |
| [`acceptance.event.append`](reviews.md#acceptanceeventappend) | `POST …/acceptance/runs/{rid}/events` | 単発 | 1000 / - | あり | 見つからなかった |
| [`acceptance.event.evaluate`](reviews.md#acceptanceeventevaluate) | `POST …/acceptance/runs/{rid}/evaluate-events` | 単発 | 1000 / - | あり | 見つからなかった |
| [`acceptance.run.finish`](reviews.md#acceptancerunfinish) | `POST …/acceptance/runs/{rid}/finish` | 単発 | 1000 / - | あり | 見つからなかった |
| [`revision.task.create`](reviews.md#revisiontaskcreate) | `POST …/revision-tasks` | 単発 | 1000 / - | あり | `browser-live-review` |
| [`revision.task.list`](reviews.md#revisiontasklist) | `GET …/revision-tasks` | 単発 | 1000 / - | なし | `browser`、`Ac` |
| [`revision.task.read`](reviews.md#revisiontaskread) | `GET …/revision-tasks/{tid}` | 単発 | 1000 / - | なし | `browser`、`Ac` |
| [`revision.task.image.read`](reviews.md#revisiontaskimageread) | `GET …/revision-tasks/{tid}/images/{shotId}` | 単発 | 1000 / - | なし | `browser`、`Ac` |
| [`revision.task.update`](reviews.md#revisiontaskupdate) | `PATCH …/revision-tasks/{tid}` | 単発 | 1000 / - | あり | `browser`、`Ac` |
| [`revision.task.image.delete`](reviews.md#revisiontaskimagedelete) | `DELETE …/revision-tasks/{tid}/images/{shotId}` | 単発 | 1000 / - | あり | `browser` |
| [`revision.task.layout.apply`](reviews.md#revisiontasklayoutapply) | `POST …/revision-tasks/{tid}/annotations/{aid}/apply-to-scene` | 単発 | 1000 / - | あり | `browser` |
| [`review.overlay.read`](reviews.md#reviewoverlayread) | `GET …/review-overlay` | チェーン (運び方は未確定) | 1000 / 35000 | なし | `browser-overlay`、Unity の拡張 |
| [`review.manifest.read`](reviews.md#reviewmanifestread) | `GET …/review-overlay/manifest` | 単発 | 1000 / - | なし | `Ac` |
| [`export.model.read`](reviews.md#exportmodelread) | `GET …/export/model.json` | 単発 | 1000 / - | なし | `browser`、`Cc` |
| [`export.flow.read`](reviews.md#exportflowread) | `GET …/export/flow.mmd` | 単発 | 1000 / - | なし | `browser` |
| [`export.document.read`](reviews.md#exportdocumentread) | `GET …/export/spec.md` | 単発 | 1000 / - | なし | `browser` |

## Notion・Concordia・ブランチの写し

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`notion-sync.status.read`](integrations.md#notion-syncstatusread) | `GET …/notion-sync` | 単発 | 1000 / - | なし | `browser` |
| [`notion-sync.settings.replace`](integrations.md#notion-syncsettingsreplace) | `PUT …/notion-sync` | 単発 | 1000 / - | あり | `browser` |
| [`notion-sync.run`](integrations.md#notion-syncrun) | `POST …/notion-sync/run` | チェーン (運び方は未確定) | 1000 / 735000 | あり | `browser` |
| [`notion-sync.delivery.retry`](integrations.md#notion-syncdeliveryretry) | `POST …/notion-sync/retry-confirmed-absent` | 単発 | 1000 / - | あり | 見つからなかった |
| [`delegation.list`](integrations.md#delegationlist) | `GET …/cc/status` | 単発 | 1000 / - | なし | `browser` |
| [`delegation.create`](integrations.md#delegationcreate) | `POST …/cc/send` | チェーン (運び方は未確定) | 1000 / 50000 | あり | `browser` |
| [`delegation.sync`](integrations.md#delegationsync) | `POST …/cc/sync` | チェーン (運び方は未確定) | 1000 / 75000 | あり | `browser` |
| [`branch-snapshot.read`](integrations.md#branch-snapshotread) | `GET …/branch-snapshot` | 単発 | 1000 / - | なし | `cli` |
| [`branch-snapshot.branch.list`](integrations.md#branch-snapshotbranchlist) | `GET …/branch-snapshot/branches` | チェーン (運び方は未確定) | 1000 / 105000 | なし | `browser` |
| [`branch-snapshot.binding.replace`](integrations.md#branch-snapshotbindingreplace) | `PUT …/branch-snapshot/binding` | 単発 | 1000 / - | あり | 見つからなかった |

## 参照・指摘・素材

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`reference.list`](materials.md#referencelist) | `GET …/references` | 単発 | 1000 / - | なし | Unity の拡張 |
| [`reference.create`](materials.md#referencecreate) | `POST …/references` | 単発 | 1000 / - | あり | Unity の拡張 (今の形では受け付けられない) |
| [`reference.delete`](materials.md#referencedelete) | `DELETE …/references/{rid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`reference.content.read`](materials.md#referencecontentread) | `GET …/references/{rid}/content` | チェーン (運び方は未確定) | 1000 / 40000 | なし | 見つからなかった |
| [`feedback.list`](materials.md#feedbacklist) | `GET …/feedback` | 単発 | 1000 / - | なし | Unity の拡張 |
| [`feedback.create`](materials.md#feedbackcreate) | `POST …/feedback` | 単発 | 1000 / - | あり | Unity の拡張 (今の形では受け付けられない) |
| [`feedback.read`](materials.md#feedbackread) | `GET …/feedback/{fid}` | 単発 | 1000 / - | なし | 見つからなかった |
| [`feedback.update`](materials.md#feedbackupdate) | `PATCH …/feedback/{fid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`feedback.comment.create`](materials.md#feedbackcommentcreate) | `POST …/feedback/{fid}/comments` | 単発 | 1000 / - | あり | 見つからなかった |
| [`asset.list`](materials.md#assetlist) | `GET …/assets` | 単発 | 1000 / - | なし | 見つからなかった |
| [`asset.create`](materials.md#assetcreate) | `POST …/assets` | 単発 | 1000 / - | あり | 見つからなかった |
| [`asset.presign`](materials.md#assetpresign) | `POST …/assets/{aid}/presign` | 単発 | 1000 / - | なし | 見つからなかった |
| [`asset.content.upload`](materials.md#assetcontentupload) | `PUT …/assets/{aid}/upload-stub` | 単発 | 1000 / - | なし | 見つからなかった |
| [`asset.finalize`](materials.md#assetfinalize) | `PATCH …/assets/{aid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`asset.delete`](materials.md#assetdelete) | `DELETE …/assets/{aid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`asset.link.replace`](materials.md#assetlinkreplace) | `PUT …/assets/links` | 単発 | 1000 / - | あり | 見つからなかった |

## 稼働の確認・利用者・project

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`service.health.read`](projects.md#servicehealthread) | `GET /api/health` | 単発 | 1000 / - | なし | `browser`、`browser-live-review`、Excubitor |
| [`auth.identity.read`](projects.md#authidentityread) | `GET /api/auth/me` | 単発 | 1000 / - | なし | `browser` |
| [`project.list`](projects.md#projectlist) | `GET /api/projects` | 単発 | 1000 / - | なし | `browser`、Unity の拡張、`Ac`、`Cc` |
| [`project.create`](projects.md#projectcreate) | `POST /api/projects` | 単発 | 1000 / - | あり | `browser` |
| [`project.read`](projects.md#projectread) | `GET …` | 単発 | 1000 / - | なし | `browser`、`Cc` |
| [`project.update`](projects.md#projectupdate) | `PATCH …` | 単発 | 1000 / - | あり | `browser` |
| [`project.delete`](projects.md#projectdelete) | `DELETE …` | 単発 | 1000 / - | あり | 見つからなかった |
| [`project.member.list`](projects.md#projectmemberlist) | `GET …/members` | 単発 | 1000 / - | なし | `browser` |
| [`project.member.create`](projects.md#projectmembercreate) | `POST …/members` | 単発 | 1000 / - | あり | 見つからなかった |
| [`project.member.update`](projects.md#projectmemberupdate) | `PATCH …/members/{mid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`project.member.delete`](projects.md#projectmemberdelete) | `DELETE …/members/{mid}` | 単発 | 1000 / - | あり | 見つからなかった |
| [`project.event.list`](projects.md#projecteventlist) | `GET …/events` | 単発 | 1000 / - | なし | `browser` |

## 共同編集

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`collab.edit`](collab.md#collabedit) | WebSocket `/ws/edit?project={pid}` | 単発 (種別ごと) | 1000 / - | あり | 見つからなかった |

## コマンド

| 名前 | 口 | 答え方 | `waitMs` / `timeoutMs` | 副作用 | 使う相手 |
|---|---|---|---|---|---|
| [`cli.database.initialize`](cli.md#clidatabaseinitialize) | `praeforma-native db-init` | 単発 | - / - | あり | `cli` |
| [`cli.database.migrate`](cli.md#clidatabasemigrate) | `praeforma-native migrate` | 単発 | - / - | あり | `cli` |
| [`cli.snapshot.write`](cli.md#clisnapshotwrite) | `praeforma-native snapshot` | 単発 | - / - | あり | `cli` |
