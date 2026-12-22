import React from 'react';
import { Link } from 'react-router';
import '../styles/project-tabs.css';

const PROJECT_TABS = [
  // 基本の 4 画面 (spec/feature/project-dashboard.md)。ダッシュボードがファーストビュー。
  { id: 'dashboard', label: 'ダッシュボード' },
  { id: 'spec-review', label: '仕様確認' },
  { id: 'flow-diagram', label: '遷移図' },
  { id: 'ux-definition', label: 'UX定義' },
  // ライブレビューで送られた指摘 (spec/feature/live-review.md)。未対応の件数を添える。
  { id: 'revision-tasks', label: '仕様修正' },
  // ここから下は「その他」に入る個別の編集画面。
  { id: 'specs', label: '仕様の編集' },
  { id: 'overview', label: '概要' },
  { id: 'ux-goal', label: 'UX' },
  // シナリオ (インゲームの詳しい流れ) は別ページ (/projects/:pid/ux-design)。選ぶとそのページへ移る。
  { id: 'scenarios', label: 'シナリオ' },
  { id: 'constraints', label: '制約' },
  { id: 'domains', label: 'ドメイン' },
  { id: 'objects', label: 'アクター' },
  { id: 'layouts', label: 'シーン' },
  { id: 'data-design', label: 'データ設計' },
  // コンセプトアート / キービジュアル / スクリーンショット (spec/feature/project-visuals.md)。企画概要書の候補になる。
  { id: 'visuals', label: 'ビジュアル' },
  { id: 'concept-sheets', label: '企画概要書' },
] as const;
export type ProjectTab = typeof PROJECT_TABS[number]['id'];
const VISIBLE_TAB_COUNT = 4;

export function parseProjectTab(value: string | null): ProjectTab {
  return PROJECT_TABS.find((item) => item.id === value)?.id ?? 'dashboard';
}

export function ProjectTabs({ pid, tab, onChange, badges = {} }: {
  pid: string; tab: ProjectTab; onChange: (tab: ProjectTab) => void;
  /** Count shown next to a tab label (e.g. open revision tasks). */
  badges?: Partial<Record<ProjectTab, number>>;
}): React.ReactElement {
  const labelOf = (item: typeof PROJECT_TABS[number]) => (badges[item.id] ? `${item.label} (${badges[item.id]})` : item.label);
  const moreButton = React.useRef<HTMLButtonElement>(null);
  const menuId = React.useId();
  const [isMoreOpen, setIsMoreOpen] = React.useState(false);
  const [order, setOrder] = React.useState<ProjectTab[]>(() => PROJECT_TABS.map((item) => item.id));
  const visibleIds = order.slice(0, VISIBLE_TAB_COUNT);
  // Memoria 同様、選択中のタブは必ず4枠内に置く。
  if (!visibleIds.includes(tab)) visibleIds[VISIBLE_TAB_COUNT - 1] = tab;
  const visible = visibleIds.flatMap((id) => PROJECT_TABS.filter((item) => item.id === id));
  const overflow = PROJECT_TABS.filter((item) => !visibleIds.includes(item.id));
  React.useEffect(() => {
    setIsMoreOpen(false);
  }, [tab]);
  return <nav className="tabbar project-tabs" aria-label="プロジェクトメニュー">
    {visible.map((item) => <button key={item.id}
      type="button" className={`tab ${tab === item.id ? 'active' : ''}`}
      aria-current={tab === item.id ? 'page' : undefined} onClick={() => onChange(item.id)}>
      {labelOf(item)}
    </button>)}
    <div className="project-tabs-more" onKeyDown={(event) => {
      if (event.key === 'Escape') {
        setIsMoreOpen(false);
        moreButton.current?.focus();
      }
    }} onBlur={(event) => {
      if (!event.currentTarget.contains(event.relatedTarget)) setIsMoreOpen(false);
    }}>
      <button ref={moreButton} type="button" className="tab"
        aria-expanded={isMoreOpen} aria-haspopup="menu" aria-controls={isMoreOpen ? menuId : undefined}
        onClick={() => setIsMoreOpen((current) => !current)}>その他</button>
      {isMoreOpen && <div id={menuId} className="project-tabs-menu" role="menu">
        {overflow.map((item) => <button key={item.id} type="button" role="menuitem"
          className="tab" onClick={() => {
            setOrder((current) => [item.id, ...current.filter((id) => id !== item.id)]);
            onChange(item.id);
            setIsMoreOpen(false);
          }}>{labelOf(item)}</button>)}
        <Link to={`/projects/${pid}/studio`} role="menuitem" className="tab"
          style={{ textDecoration: 'none' }} onClick={() => setIsMoreOpen(false)}>
          要件定義モード
        </Link>
        <Link to={`/projects/${pid}/flow`} role="menuitem" className="tab"
          style={{ textDecoration: 'none' }} onClick={() => setIsMoreOpen(false)}>
          ScreenFlow
        </Link>
      </div>}
    </div>
  </nav>;
}
