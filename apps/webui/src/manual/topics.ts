// The manual's lookups, apart from drawing it: which topic belongs to a place in the app, a topic's
// counterpart in the other version, and search. Topics come from manual.gen.ts (scripts/gen-manual.mjs).
import { MANUAL, type ManualNode, type ManualTopic, type ManualVersion } from "./manual.gen";

// A topic's words, read from its tree once (the bundle carries the text only once).
const words = new Map<ManualTopic, string>();
function flatten(nodes: ManualNode[], out: string[]): void {
  for (const n of nodes) {
    if (typeof n === "string") out.push(n);
    else flatten(n.slice(2) as ManualNode[], out);
    if (typeof n !== "string" && /^(p|li|h2|h3|td|th|pre)$/.test(n[0])) out.push(" ");
  }
}
export function textOf(t: ManualTopic): string {
  let s = words.get(t);
  if (s === undefined) {
    const out: string[] = [];
    flatten(t.nodes, out);
    s = out.join("").replace(/\s+/g, " ").trim();
    words.set(t, s);
  }
  return s;
}

export const VERSIONS: { value: ManualVersion; label: string }[] = [
  { value: "everyday", label: "Everyday" },
  { value: "in-depth", label: "In depth" },
];

export function topics(v: ManualVersion): ManualTopic[] {
  return MANUAL[v];
}

export function topic(v: ManualVersion, id: string): ManualTopic | undefined {
  return MANUAL[v].find((t) => t.id === id);
}

/** The topic for a place in the app ("sound/eq", "settings/zones", "room"): one that names the place
 * exactly, else one that names its area ("sound"), else the first. */
export function topicFor(v: ManualVersion, area: string): ManualTopic {
  const all = MANUAL[v];
  const exact = all.find((t) => t.areas.includes(area));
  if (exact) return exact;
  const top = area.split("/")[0] ?? "";
  return all.find((t) => t.areas.includes(top)) ?? all[0]!;
}

export const other = (v: ManualVersion): ManualVersion => (v === "everyday" ? "in-depth" : "everyday");

/** Previous and next topics in reading order. */
export function neighbours(v: ManualVersion, id: string): { prev?: ManualTopic; next?: ManualTopic } {
  const all = MANUAL[v];
  const i = all.findIndex((t) => t.id === id);
  return { prev: i > 0 ? all[i - 1] : undefined, next: i >= 0 && i < all.length - 1 ? all[i + 1] : undefined };
}

export interface Hit {
  topic: ManualTopic;
  snippet: string;
  score: number;
}

/** Topics that mention every word of the query, best first: a title match before a summary match
 * before one in the text. The snippet is the text around the first match. */
export function search(v: ManualVersion, query: string, limit = 8): Hit[] {
  const words = query.toLowerCase().split(/\s+/).filter((w) => w.length > 1);
  if (!words.length) return [];
  const hits: Hit[] = [];
  for (const t of MANUAL[v]) {
    const title = t.title.toLowerCase();
    const summary = t.summary.toLowerCase();
    const full = textOf(t);
    const text = full.toLowerCase();
    let score = 0;
    let all = true;
    for (const w of words) {
      if (title.includes(w)) score += 10;
      else if (summary.includes(w)) score += 4;
      else if (text.includes(w)) score += 1;
      else all = false;
    }
    if (!all) continue;
    const at = text.indexOf(words[0]!);
    const from = Math.max(0, at - 50);
    const snippet = at < 0 ? t.summary : `${from > 0 ? "…" : ""}${full.slice(from, at + 90).trim()}…`;
    hits.push({ topic: t, snippet, score });
  }
  return hits.sort((a, b) => b.score - a.score || a.topic.order - b.topic.order).slice(0, limit);
}

/** "#in-depth/room" or "#everyday/room--measuring": the version, the topic and a heading in it. */
export function parseHash(hash: string): { version: ManualVersion; id: string; heading?: string } | null {
  const m = /^#?(everyday|in-depth)\/([a-z0-9-]+?)(?:--([a-z0-9-]+))?$/.exec(hash);
  if (!m) return null;
  return { version: m[1] as ManualVersion, id: m[2]!, heading: m[3] ? `${m[2]}--${m[3]}` : undefined };
}
