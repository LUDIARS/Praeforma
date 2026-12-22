// @spec PF-LR-6 反映は人が押したときだけ
import type { submitRevisionTask } from '../src/lib/revision-task-submit.ts';
import type { ContractOf } from './contract-types.ts';

/** C-29: registering a submission (even one with layout annotations) applies nothing to a Pf scene. */
export default {
  post: (result) => {
    if (result.body.replayed) return true;
    return result.body.task.layoutApplied.length === 0 ? true : 'a new registration recorded an applied layout';
  },
} satisfies ContractOf<typeof submitRevisionTask>;
