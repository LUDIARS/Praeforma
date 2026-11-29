import type { projectSceneRequirements } from '../src/lib/unity-scene-specs.ts';
import type { ContractOf } from './contract-types.ts';

export default {
  post: (result, scopedSpecs, boundIds, fragments) =>
    result.specs.length === scopedSpecs.filter((item) => boundIds.includes(item.id)).length &&
    result.specs.every((item) => scopedSpecs.includes(item) && boundIds.includes(item.id)) &&
    result.fragments === fragments,
} satisfies ContractOf<typeof projectSceneRequirements>;
