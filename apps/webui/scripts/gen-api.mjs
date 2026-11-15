// Generates src/api/methods.gen.ts from the daemon's API schema (docs/api-schema.json), so the web client's
// methods, parameter types and limits are the daemon's own. Run: node scripts/gen-api.mjs [--check]
import { readFileSync, writeFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const schemaPath = resolve(here, '../../../docs/api-schema.json');
const outPath = resolve(here, '../src/api/methods.gen.ts');

function tsType(p) {
  switch (p.type) {
    case 'string':
    case 'device_id':
      return 'string';
    case 'number':
    case 'integer':
      return 'number';
    case 'boolean':
      return 'boolean';
    case 'choice':
      return p.choices.map((c) => JSON.stringify(c)).join(' | ');
    case 'object':
      return p.fields?.length ? `{ ${p.fields.map(field).join('; ')} }` : 'Record<string, unknown>';
    case 'array':
      return p.fields?.length ? `Array<{ ${p.fields.map(field).join('; ')} }>` : 'unknown[]';
    default:
      return 'unknown';
  }
}

function field(p) {
  return `${JSON.stringify(p.name)}${p.required ? '' : '?'}: ${tsType(p)}`;
}

export function generate(schema) {
  const lines = [
    '// Generated from docs/api-schema.json by scripts/gen-api.mjs. Do not edit: run `npm run gen`.',
    '',
    '/* eslint-disable */',
    'export interface Methods {',
  ];
  for (const m of schema.methods) lines.push(`  ${JSON.stringify(m.name)}: { ${(m.params ?? []).map(field).join('; ')} };`);
  lines.push('}', '', 'export type MethodName = keyof Methods;', '');
  lines.push('/** Numeric limits, as the daemon declares them: a control never offers what the daemon refuses. */');
  lines.push('export const LIMITS = {');
  for (const m of schema.methods) {
    const nums = (m.params ?? []).filter((p) => p.type === 'number');
    if (!nums.length) continue;
    lines.push(`  ${JSON.stringify(m.name)}: { ${nums.map((p) => `${p.name}: { min: ${p.min}, max: ${p.max} }`).join(', ')} },`);
  }
  lines.push('} as const;', '');
  lines.push(`export const EVENT_TYPES = [${schema.events.map((e) => JSON.stringify(e.type)).join(', ')}] as const;`);
  lines.push('export type EventType = (typeof EVENT_TYPES)[number];', '');
  return lines.join('\n');
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const text = generate(JSON.parse(readFileSync(schemaPath, 'utf8')));
  if (process.argv.includes('--check')) {
    if (readFileSync(outPath, 'utf8') !== text) {
      console.error('src/api/methods.gen.ts is out of date: run npm run gen');
      process.exit(1);
    }
  } else {
    writeFileSync(outPath, text);
  }
}
