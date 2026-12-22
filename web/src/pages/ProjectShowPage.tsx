import '../styles/project-home-theme.css';
import React from 'react';
import { Link, useNavigate, useParams, useSearchParams } from 'react-router';
import { useQuery } from '@tanstack/react-query';
import { api } from '../lib/api.ts';
import { DomainDefinitionsPanel } from '../components/domain-definitions/DomainDefinitionsPanel.tsx';
import { useFocusEntity } from '../lib/deeplink.ts';
import { ProjectUxGoal } from '../components/ProjectUxGoal.tsx';
import { ProjectConstraints } from '../components/ProjectConstraints.tsx';
import { BranchSnapshotPanel } from '../components/BranchSnapshotPanel.tsx';
import { ProjectTabs, parseProjectTab, type ProjectTab } from '../components/ProjectTabs.tsx';
import { ActorRegistration } from '../components/registration/ActorRegistration.tsx';
import { SceneRegistration } from '../components/registration/SceneRegistration.tsx';
import { SceneProposals } from '../components/registration/SceneProposals.tsx';
import { SpecRegistration } from '../components/registration/SpecRegistration.tsx';
import { ActorCards } from '../components/ActorCards.tsx';
import { DataDesignPanel } from '../components/data-design/DataDesignPanel.tsx';
import { ProjectTodos } from '../components/ProjectTodos.tsx';
import { SpecReviewHome } from '../components/specs/SpecReviewHome.tsx';
import { ProjectDashboard } from '../components/dashboard/ProjectDashboard.tsx';
import { SceneMapView } from '../components/scene-map/SceneMapView.tsx';
import { UxDefinitionView } from '../components/ux-definition/UxDefinitionView.tsx';
import { SpecWorkspace } from '../components/specs/SpecWorkspace.tsx';
import { StructuredSpecList } from '../components/specs/StructuredSpecList.tsx';
import { NotionSyncSettings } from '../components/specs/NotionSyncSettings.tsx';
import { ConceptSheetWorkspace } from '../components/concept-sheets/ConceptSheetWorkspace.tsx';
import { ProjectVisuals } from '../components/visuals/ProjectVisuals.tsx';
import { RevisionTaskWorkspace } from '../components/revision-tasks/RevisionTaskWorkspace.tsx';
import { revisionTaskApi } from '../lib/revision-tasks-api.ts';

export function ProjectShowPage(): React.ReactElement {
  const { pid } = useParams();
  const [searchParams, setSearchParams] = useSearchParams();
  const navigate = useNavigate();
  // Thaleia ディープリンク `?tab=&focus=` を消費する (発行側契約は lib/deeplink.ts 参照)。
  // 選択の正本はURL。タブ追加・直接URL・戻る/進むを同じ定義で処理する。
  const tab = parseProjectTab(searchParams.get('tab'));
  const focus = searchParams.get('focus');
  const projectQ = useQuery({
    queryKey: ['project', pid],
    queryFn: () => api.getProject(pid!),
    enabled: !!pid,
  });
  const membersQ = useQuery({
    queryKey: ['project-members', pid],
    queryFn: () => api.listMembers(pid!),
    enabled: !!pid && tab === 'overview',
  });
  // domains タブは DomainDefinitionsPanel が自前で取得する (ここでは引かない)。
  const objectsQ = useQuery({
    queryKey: ['objects', pid],
    queryFn: () => api.listObjects(pid!),
    enabled: !!pid && tab === 'objects',
  });
  const layoutsQ = useQuery({
    queryKey: ['layouts', pid],
    queryFn: () => api.listLayouts(pid!),
    enabled: !!pid && (tab === 'layouts' || tab === 'overview'),
  });
  const specsQ = useQuery({
    queryKey: ['specs', pid],
    queryFn: () => api.listSpecs(pid!),
    enabled: !!pid && (tab === 'specs' || tab === 'spec-review'),
  });

  // タブ「仕様修正」に未対応の件数を添える (spec/feature/live-review.md §4)。
  const revisionCountsQ = useQuery({
    queryKey: ['revision-tasks', pid, 'tab-count'],
    queryFn: () => revisionTaskApi.list(pid!, { status: 'open', limit: 1 }),
    enabled: !!pid,
  });

  function openTab(next: ProjectTab, focusCode: string | null = null): void {
    setSearchParams((current) => {
      const params = new URLSearchParams(current);
      params.set('tab', next);
      params.delete('spec_kind');
      if (focusCode) params.set('focus', focusCode); else params.delete('focus');
      return params;
    });
  }

  function openSpecs(kind: 'structured' | 'fragment'): void {
    setSearchParams((current) => {
      const params = new URLSearchParams(current);
      params.set('tab', 'specs');
      params.set('spec_kind', kind);
      params.delete('focus');
      return params;
    });
  }

  // 該当タブのデータ取得が完了したら `?focus` のエンティティへスクロール/ハイライトする。
  const focusReady =
    (tab === 'specs' && specsQ.isSuccess) ||
    (tab === 'spec-review' && specsQ.isSuccess) ||
    (tab === 'layouts' && layoutsQ.isSuccess);
  const { notFound: focusNotFound } = useFocusEntity(focus, focusReady);

  if (!pid) return <p>missing project id</p>;
  if (projectQ.isLoading) return <p>loading…</p>;
  if (projectQ.isError || !projectQ.data) return <p style={{ color: 'var(--danger)' }}>取得失敗</p>;
  const p = projectQ.data.project;

  const isHome = ['dashboard', 'spec-review', 'flow-diagram', 'ux-definition'].includes(tab);
  return (
    <div className={isHome ? 'pf-project-home' : undefined}>
      {/* 見出しは名前と説明だけにする。シナリオはタブ、ScreenFlow は「その他」から開く。 */}
      <div className="panel pf-project-heading">
        <h2 style={{ margin: 0 }}>{p.name}</h2>
        {p.description && <p style={{ color: 'var(--muted)', marginBottom: 0 }}>{p.description}</p>}
      </div>

      {focusNotFound && (
        <div className="panel" style={{ borderColor: 'var(--danger)', color: 'var(--danger)' }}>
          リンク先の項目「{focusNotFound}」が見つかりませんでした (ページは表示しています)。
        </div>
      )}

      <ProjectTabs key={`tabs:${pid}`} pid={pid} tab={tab} badges={{ 'revision-tasks': revisionCountsQ.data?.counts.open ?? 0 }} onChange={(next) => {
        // シナリオは別ページ。タブからそのまま移る (PF-GOAL-W4)。
        if (next === 'scenarios') { void navigate(`/projects/${pid}/ux-design`); return; }
        setSearchParams((current) => {
          const params = new URLSearchParams(current);
          params.set('tab', next);
          params.delete('focus');
          return params;
        });
      }} />

      {tab === 'dashboard' && <ProjectDashboard key={`dashboard:${pid}`} pid={pid} onOpenTab={(next) => openTab(next)} />}
      {tab === 'flow-diagram' && <SceneMapView key={`scene-map:${pid}`} pid={pid} discoverScenes={!!p.anatomiaRepo} onOpenSpec={(code) => openTab('spec-review', code)} />}
      {tab === 'ux-definition' && <UxDefinitionView key={`ux-definition:${pid}`} pid={pid} />}
      {tab === 'spec-review' && <SpecReviewHome key={`spec-review:${pid}`} pid={pid} focus={focus} onOpenSpecs={openSpecs} />}
      {tab === 'ux-goal' && <ProjectUxGoal key={`ux-goal:${pid}`} pid={pid} />}
      {tab === 'ux-goal' && <BranchSnapshotPanel key={`branch-snapshot:${pid}`} pid={pid} />}
      {tab === 'constraints' && <ProjectConstraints key={`constraints:${pid}`} pid={pid} />}
      {tab === 'scenarios' && <section className="panel">
        <h3>シナリオ</h3>
        <p>インゲームの詳しい流れは、シナリオのページで設計します。</p>
        <Link to={`/projects/${pid}/ux-design`} className="primary" style={{ textDecoration: 'none' }}>シナリオを開く</Link>
      </section>}
      {tab === 'data-design' && <DataDesignPanel key={`data-design:${pid}`} pid={pid} />}
      {tab === 'visuals' && <ProjectVisuals key={`visuals:${pid}`} pid={pid} />}
      {tab === 'revision-tasks' && <RevisionTaskWorkspace key={`revision-tasks:${pid}`} pid={pid} />}
      {tab === 'concept-sheets' && <section key={`concept-sheets:${pid}`} className="panel">
        <ConceptSheetWorkspace pid={pid} initialSheetId={searchParams.get('sheet')} />
      </section>}

      {tab === 'overview' && (
        <>
          <div className="panel" style={{ fontSize: 12, color: 'var(--muted)' }}>
            {p.id} / platforms: {p.platforms.join(', ')}
          </div>
          <ProjectTodos key={`todos:${pid}`} pid={pid} />
          <NotionSyncSettings key={`notion-sync:${pid}`} pid={pid} />
          <div className="panel">
            <h3>メンバー ({membersQ.data?.items.length ?? 0})</h3>
            <ul className="item-list">
              {membersQ.data?.items.map((m) => (
                <li key={m.id} className="item-row">
                  <div className="label">
                    {m.display_name ?? m.user_id} <span className="role-badge">{m.role}</span>
                  </div>
                  <div className="meta">{m.user_id}</div>
                </li>
              ))}
            </ul>
          </div>
          <div className="panel">
            <h3>シーン ({layoutsQ.data?.items.length ?? 0})</h3>
            <ul className="item-list">
              {layoutsQ.data?.items.map((l) => (
                <li key={l.id} className="item-row">
                  <Link to={`/projects/${pid}/layouts/${l.id}`}>{l.name}</Link>
                  <div className="meta">{l.kind}</div>
                </li>
              ))}
            </ul>
          </div>
        </>
      )}

      {tab === 'domains' && <DomainDefinitionsPanel key={`domains:${pid}`} pid={pid} />}

      {tab === 'objects' && (
        <div className="panel">
          <ActorRegistration key={pid} pid={pid} />
          <h3>アクター</h3>
          {objectsQ.isLoading && <p>読み込み中…</p>}
          {objectsQ.isError && <p role="alert">アクターを取得できませんでした。</p>}
          {objectsQ.isSuccess && objectsQ.data.items.length === 0 && <p>アクターは未登録です。</p>}
          <ActorCards pid={pid} actors={objectsQ.data?.items ?? []} />
        </div>
      )}

      {tab === 'layouts' && (
        <div className="panel">
          <SceneRegistration key={pid} pid={pid} />
          <SceneProposals key={`proposals-${pid}`} pid={pid} />
          <h3>シーン</h3>
          {layoutsQ.isLoading && <p>読み込み中…</p>}
          {layoutsQ.isError && <p role="alert">シーンを取得できませんでした。</p>}
          <ul className="item-list">
            {layoutsQ.data?.items.map((l) => (
              <li key={l.id} className="item-row" data-focus={l.name}>
                <Link to={`/projects/${pid}/layouts/${l.id}`}>{l.name}</Link>
                <div className="meta">{l.kind} {l.is_default && '(default)'}</div>
              </li>
            ))}
          </ul>
        </div>
      )}

      {tab === 'specs' && (
        <SpecWorkspace key={`specs:${pid}`} pid={pid}>
          <SpecRegistration key={pid} pid={pid} />
          <h3>ストラクチャード</h3>
          {specsQ.isLoading && <p>読み込み中…</p>}
          {specsQ.isError && <p role="alert">仕様を取得できませんでした。</p>}
          {specsQ.isSuccess && specsQ.data.items.length === 0 && <p>ストラクチャードはありません。</p>}
          <StructuredSpecList pid={pid!} specs={specsQ.data?.items ?? []} focus={focus} />
        </SpecWorkspace>
      )}
    </div>
  );
}
