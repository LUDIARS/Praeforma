import { z } from 'zod';
import { extractJson, runClaude } from './llm.ts';
import { AppError } from './errors.ts';
import type { AnatomiaDomainSummary } from './anatomia-domain-organization.ts';

const stringList = z.array(z.string().trim().min(1).max(1000)).max(30).default([]);

const candidateSchema = z.object({
  name: z.string().trim().min(1).max(200),
  purpose: z.string().trim().min(1).max(4000),
  classification: z.enum(['core', 'supporting', 'generic']),
  use_case_ids: z.array(z.string().trim().min(1)).min(1),
  responsibilities: stringList,
  business_rules: stringList,
  in_scope: stringList,
  out_of_scope: stringList,
  collaborations: stringList,
  assumptions: stringList,
  unresolved_questions: stringList,
  alternatives: stringList,
  confidence: z.number().min(0).max(1),
  rationale: z.string().trim().min(1).max(4000),
  existing_domain_refs: stringList,
}).strict();

const resultSchema = z.object({ candidates: z.array(candidateSchema).min(1).max(12) }).strict();

export type UxBoundaryCandidate = z.infer<typeof candidateSchema>;

export async function analyzeUxBoundaries(
  claudeBin: string,
  input: {
    scenario: {
      name: string;
      actor: string;
      context: string;
      goal: string;
      successOutcome: string;
    };
    useCases: Array<{
      id: string;
      title: string;
      userIntent: string;
      trigger: string;
      preconditions: string[];
      successOutcome: string;
      failureOutcomes: string[];
      interruptionRecovery: string;
    }>;
    anatomiaDomains: AnatomiaDomainSummary[];
    note: string | null;
  },
): Promise<{ candidates: UxBoundaryCandidate[] }> {
  const prompt = [
    'あなたはUXからコアドメインの候補境界を分解する設計支援者です。',
    '画面、シーン、フレーム、UI部品をドメインへ所属させてはいけません。',
    'ユーザーの意図、ユースケース、成立させる業務ルールから責務と境界を提案してください。',
    '候補は人間レビュー前の案です。確定・承認を表す表現を使わないでください。',
    'supporting/generic と判断した領域は Praeforma のコア境界に採用せず、Anatomia管理候補として示してください。',
    '既存Anatomiaドメインを重複作成せず、関係するIDを existing_domain_refs に入れてください。',
    '',
    `UXシナリオ: ${JSON.stringify(input.scenario)}`,
    `ユースケース: ${JSON.stringify(input.useCases)}`,
    `Anatomia既存ドメイン: ${JSON.stringify(input.anatomiaDomains)}`,
    input.note ? `人間の補足: ${input.note}` : '',
    '',
    '出力はJSONだけにしてください。confidenceは0..1です。',
    '{"candidates":[{"name":"...","purpose":"...","classification":"core","use_case_ids":["..."],"responsibilities":[],"business_rules":[],"in_scope":[],"out_of_scope":[],"collaborations":[],"assumptions":[],"unresolved_questions":[],"alternatives":[],"confidence":0.5,"rationale":"...","existing_domain_refs":[]}]}',
  ].filter(Boolean).join('\n');
  const raw = extractJson<unknown>(await runClaude(claudeBin, prompt));
  return resultSchema.parse(raw);
}
