// Device and scene names come from nearby devices and from users: they must only ever be text. React
// escapes what it renders; this keeps our own code from going around it.
import { readdirSync, readFileSync, statSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

import { describe, expect, it } from 'vitest';

function files(dir: string): string[] {
  return readdirSync(dir).flatMap((n: string): string[] => {
    const p = join(dir, n);
    return statSync(p).isDirectory() ? files(p) : /\.(ts|tsx)$/.test(n) && !n.endsWith('.test.ts') ? [p] : [];
  });
}

describe('untrusted text never becomes HTML', () => {
  it('no source uses innerHTML, outerHTML, insertAdjacentHTML, dangerouslySetInnerHTML or eval', () => {
    const src = files(fileURLToPath(new URL('.', import.meta.url)));
    expect(src.length).toBeGreaterThan(10);
    for (const f of src) {
      const text = readFileSync(f, 'utf8');
      for (const bad of ['innerHTML', 'outerHTML', 'insertAdjacentHTML', 'dangerouslySetInnerHTML', 'eval(', 'new Function(']) {
        expect(text.includes(bad), `${f} uses ${bad}`).toBe(false);
      }
    }
  });
});
