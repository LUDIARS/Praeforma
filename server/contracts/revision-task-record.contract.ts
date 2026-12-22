// @spec PF-LR §8.1 payload, §8.3 断片
import type { buildRevisionTaskRecord } from '../src/lib/revision-task-record.ts';
import { revisionTaskTitle } from '../../shared/live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-25: the payload holds no image bytes, the fragment fits 20000 chars and ends with the task id. */
export default {
  post: (record, submission, taskId) => {
    if (record.payloadJson.includes('"dataBase64"')) return 'payload keeps image bytes';
    if (record.fragmentContent.length > 20000) return 'fragment exceeds 20000 chars';
    if (!record.fragmentContent.endsWith(`\n仕様修正タスク: ${taskId}`)) return 'fragment does not end with the task id';
    if (record.annotationCount !== submission.annotations.length) return 'annotation count differs';
    if (record.title !== revisionTaskTitle(submission)) return 'title differs from the shared rule';
    return true;
  },
} satisfies ContractOf<typeof buildRevisionTaskRecord>;
