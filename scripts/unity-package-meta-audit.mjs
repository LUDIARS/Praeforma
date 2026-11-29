import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:0a344a72 */
import augurContract_7bf3c354 from './contracts/unity-package-meta-coverage.contract.mjs'; /* augur-inject:contract-predicate:8bf0f228 */
import augurContract_4da299bd from './contracts/unity-package-meta-guids.contract.mjs'; /* augur-inject:contract-predicate:cd67a057 */

export function scanPackageAssets(packages) {
  const assets = [];
  const metadata = new Map();

  function walk(directory) {
    for (const entry of readdirSync(directory, { withFileTypes: true })) {
      const path = join(directory, entry.name);
      if (entry.isDirectory()) {
        assets.push({ path, directory: true });
        walk(path);
      } else if (!entry.isFile()) {
        throw new Error(`Unsupported package entry: ${path}`);
      } else if (entry.name.endsWith('.meta')) {
        metadata.set(path, readFileSync(path, 'utf8'));
      } else {
        assets.push({ path, directory: false });
      }
    }
  }

  for (const root of packages) walk(root);
  return { assets, metadata };
}

export const findMissingMetadata = contract((assets, metadata) => {
  return assets.filter(({ path }) => !metadata.has(`${path}.meta`));
}, { ...augurContract_7bf3c354, contractId: 'C-15', mode: 'observe', sample: 1, where: 'scripts/unity-package-meta-audit.mjs:28', rule: 'contract-wrap', id: '7bf3c354' }) /* augur-inject:contract-wrap:7bf3c354 */;

export const auditMetadataGuids = contract((metadata) => {
  const problems = [];
  const guids = new Set();

  for (const [path, content] of metadata) {
    const lines = content.split(/\r?\n/).filter(line => line.startsWith('guid:'));
    const guid = lines[0]?.slice('guid:'.length).trim().toLowerCase();
    if (lines.length !== 1 || !/^[0-9a-f]{32}$/.test(guid)) {
      problems.push(`Invalid GUID: ${path}`);
    } else if (guids.has(guid)) {
      problems.push(`Duplicate GUID ${guid}: ${path}`);
    } else {
      guids.add(guid);
    }
  }
  return { problems, guids };
}, { ...augurContract_4da299bd, contractId: 'C-16', mode: 'observe', sample: 1, where: 'scripts/unity-package-meta-audit.mjs:32', rule: 'contract-wrap', id: '4da299bd' }) /* augur-inject:contract-wrap:4da299bd */;
