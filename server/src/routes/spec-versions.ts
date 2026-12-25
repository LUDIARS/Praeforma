import { Hono } from 'hono';
import { bodyLimit } from 'hono/body-limit';
import { z } from 'zod';
import { ulid } from 'ulid';
import { requireAuth,getIdentity } from '../middleware/require-auth.ts';
import { requireRole } from '../middleware/require-role.ts';
import type { ProjectRole } from '../db/schema/project.ts';
import { versionRows,versionBatch,parseStored } from '../db/spec-version-store.ts';
import { reconstructionMaterial,readSpecHead } from '../lib/reconstruction-material.ts';
import { validateReconstruction,writeReconstruction } from '../lib/reconstruction-writer.ts';
import { confirmReconstruction,recordSpecRelease } from '../lib/reconstruction-commit.ts';
import { AppError } from '../lib/errors.ts';
import { withWaitSlot } from '../lib/wait-slots.ts';
import { reconstructionScopeSchema,parseOptionalJson } from '../lib/spec-sprint-input.ts';
import { readSprint } from '../lib/spec-sprint-store.ts';
import { sprintProposal,applyDecision } from '../lib/reconstruction-decision.ts';
import type { ReconstructionProposal,ReconstructionMaterial,ReconstructionPlan } from '../../../shared/spec-versioning.ts';
import { externalReconstructionSchema,reconstructionDecisionSchema,versionLabel } from '../../../shared/spec-versioning.ts';
const view:readonly ProjectRole[]=['owner','planner','designer','programmer','reviewer','viewer'];
const edit:readonly ProjectRole[]=['owner','planner'];
const active=new Set<string>();
type Writer=(binary:string,material:ReconstructionMaterial)=>Promise<ReconstructionPlan>;
export function makeSpecVersionRouter(binary:string,writer:Writer=writeReconstruction):Hono {
  const small=bodyLimit({maxSize:32768});const large=bodyLimit({maxSize:4*1024*1024});
  // 外部案は全文入りの統合案を運ぶので、そのルートだけ上限を広げる。
  const r=new Hono();r.use('*',requireAuth,requireRole(view),(c,next)=>c.req.path.endsWith('/reconstructions/external')?large(c,next):small(c,next));
  r.use('*',async(c,next)=>{const rows=await versionRows('SELECT id FROM projects WHERE id=? AND deleted_at IS NULL',[c.req.param('pid')!]);if(!rows.length)throw AppError.notFound('project_not_found');await next();});
  r.get('/',async c=>{
    const pid=c.req.param('pid')!;const offset=Number(c.req.query('offset')??0);if(!Number.isInteger(offset)||offset<0)throw AppError.badRequest('invalid_page');
    const head=await readSpecHead(pid);const logs=await versionRows('SELECT id,version,kind,payload,created_at FROM spec_version_logs WHERE project_id=? ORDER BY revision DESC LIMIT 21 OFFSET ?',[pid,offset]);
    return c.json({head,version:versionLabel(head),canEdit:edit.includes(c.get('projectRole')),hasMore:logs.length>20,logs:logs.slice(0,20).map(row=>({...row,payload:parseStored<unknown>(row.payload)}))});
  });
  r.post('/reconstructions',requireRole(edit),async c=>{
    const pid=c.req.param('pid')!;
    const scope=reconstructionScopeSchema.safeParse(parseOptionalJson(await c.req.text()));
    if(!scope.success)throw AppError.badRequest('invalid_reconstruction_scope');const sprintId=scope.data?.sprintId??null;
    if(sprintId)await readSprint(pid,sprintId);
    if(active.has(pid))throw new AppError('reconstruction_busy',429);active.add(pid);
    try {
      const material=await reconstructionMaterial(pid,{sprintId});if(!material.fragments.length)throw AppError.badRequest('no_pending_fragments');if(!material.domains.length)throw AppError.badRequest('domain_required');
      const plan=await withWaitSlot('llm',()=>writer(binary,material));const id=ulid();
      const proposal:ReconstructionProposal={id,material,plan,confirmedVersion:null};
      await versionBatch([{sql:'INSERT INTO spec_reconstructions(id,project_id,payload) SELECT ?,id,? FROM projects WHERE id=? AND deleted_at IS NULL',args:[id,JSON.stringify(proposal),pid],affected:1}]);
      return c.json({proposal},201);
    } finally {active.delete(pid);}
  });
  // 外部で作成した案を、指定した未処理断片だけの資料と組にして登録する。確定は画面で人が行う。
  r.post('/reconstructions/external',requireRole(edit),async c=>{
    const parsed=externalReconstructionSchema.safeParse(await c.req.json().catch(()=>null));
    if(!parsed.success)throw AppError.badRequest('invalid_reconstruction',parsed.error.flatten());
    const pid=c.req.param('pid')!;if(active.has(pid))throw new AppError('reconstruction_busy',429);active.add(pid);
    try {
      const {fragmentIds,plan}=parsed.data;
      const material=await reconstructionMaterial(pid,{fragmentIds});if(!material.domains.length&&plan.changes.length)throw AppError.badRequest('domain_required');
      validateReconstruction(material,plan);const id=ulid();
      const proposal:ReconstructionProposal={id,material,plan,confirmedVersion:null,fragmentScope:fragmentIds};
      await versionBatch([{sql:'INSERT INTO spec_reconstructions(id,project_id,payload) SELECT ?,id,? FROM projects WHERE id=? AND deleted_at IS NULL',args:[id,JSON.stringify(proposal),pid],affected:1}]);
      return c.json({proposal},201);
    } finally {active.delete(pid);}
  });
  r.get('/reconstructions',requireRole(edit),async c=>{
    // PF-SPRINT-9: sprintId 指定時はそのスプリントの未確定案だけを返す。
    const pid=c.req.param('pid')!;const sprintId=c.req.query('sprintId');
    if(sprintId!==undefined){await readSprint(pid,sprintId);return c.json({proposal:await sprintProposal(pid,sprintId)});}
    const rows=await versionRows('SELECT payload FROM spec_reconstructions WHERE project_id=? AND confirmed_version IS NULL ORDER BY id DESC LIMIT 1',[c.req.param('pid')!]);
    return c.json({proposal:rows[0]?parseStored<ReconstructionProposal>(rows[0].payload):null});
  });
  // 案を番号で読む。 確定した案も読める。 資料は大きいので、 part で変更だけ・資料だけを選べる。
  r.get('/reconstructions/:rid',requireRole(edit),async c=>{
    const part=c.req.query('part');
    if(part!==undefined&&part!=='plan'&&part!=='material')throw AppError.badRequest('invalid_part');
    const [row]=await versionRows('SELECT payload,confirmed_version FROM spec_reconstructions WHERE id=? AND project_id=?',[c.req.param('rid')!,c.req.param('pid')!]);
    if(!row)throw AppError.notFound('reconstruction_not_found');
    // 保存した中身は、 作った時の未確定のまま
    const proposal:Partial<ReconstructionProposal>={...parseStored<ReconstructionProposal>(row.payload),confirmedVersion:row.confirmed_version as string|null};
    if(part)delete proposal[part==='plan'?'material':'plan'];
    return c.json({proposal});
  });
  r.post('/reconstructions/:rid/confirm',requireRole(edit),async c=>{
    const pid=c.req.param('pid')!;const [row]=await versionRows('SELECT payload,confirmed_version FROM spec_reconstructions WHERE id=? AND project_id=?',[c.req.param('rid')!,pid]);
    if(!row)throw AppError.notFound('reconstruction_not_found');if(row.confirmed_version)throw AppError.conflict('reconstruction_already_confirmed');
    return c.json({version:await confirmReconstruction(pid,parseStored<ReconstructionProposal>(row.payload),getIdentity(c).userId)});
  });
  // PF-SPRINT-9: 変更ごとに確定/棄却を決めて確定する。棄却した変更の断片は理由付きで棄却として記録する。
  r.post('/reconstructions/:rid/decide',requireRole(edit),async c=>{
    const parsed=reconstructionDecisionSchema.safeParse(await c.req.json().catch(()=>null));
    if(!parsed.success)throw AppError.badRequest('invalid_reconstruction_decision',parsed.error.flatten());
    const pid=c.req.param('pid')!;const [row]=await versionRows('SELECT payload,confirmed_version FROM spec_reconstructions WHERE id=? AND project_id=?',[c.req.param('rid')!,pid]);
    if(!row)throw AppError.notFound('reconstruction_not_found');if(row.confirmed_version)throw AppError.conflict('reconstruction_already_confirmed');
    const proposal=parseStored<ReconstructionProposal>(row.payload);const plan=applyDecision(proposal.plan,parsed.data);validateReconstruction(proposal.material,plan);
    return c.json({version:await confirmReconstruction(pid,{...proposal,plan},getIdentity(c).userId)});
  });
  r.post('/releases',requireRole(edit),async c=>{
    const parsed=z.object({expectedRevision:z.number().int().min(0),note:z.string().trim().min(1).max(2000)}).strict().safeParse(await c.req.json().catch(()=>null));
    if(!parsed.success)throw AppError.badRequest('release_note_required');const head=await readSpecHead(c.req.param('pid')!);if(head.revision!==parsed.data.expectedRevision)throw AppError.conflict('spec_version_conflict');
    return c.json({version:await recordSpecRelease(c.req.param('pid')!,head,parsed.data.note,getIdentity(c).userId)});
  });
  return r;
}
