// The manual, from docs/manual/{everyday,in-depth}/*.md, written two ways:
//   src/manual/manual.gen.ts   every topic as a tree of elements ([tag, attributes, ...children], classes
//                              only: the daemon's CSP forbids inline styles, and the page never inserts
//                              HTML), its areas, and the glossary (search reads the text from the tree)
//   packaging/man/huysync.7    the same, for `man huysync`
// A file of the same name in both folders is the same topic in the other version: they link to each
// other. No dependency: the Markdown is a small subset, the one the manual is written in.
//
// Front matter, between --- lines: title, summary, areas (where in the app it belongs: "speakers",
// "sound/eq", "settings/zones"), order.
// Markdown: ## and ### headings, paragraphs, - and 1. lists, | tables |, ``` code (```sh is a command,
// copyable), `code`, **bold**, *italic*, [text](#topic) or [text](#topic/heading) or [text](https://...),
// > Tip: / > Note: / > Careful: callouts, [[term]] for a glossary term, {live:NAME} for a live figure,
// and :::try AREA Label::: for a button that goes there.
//
//   node scripts/gen-manual.mjs           write both
//   node scripts/gen-manual.mjs --check   fail if either is not what the sources make
import { readdirSync, readFileSync, writeFileSync, existsSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, "../../..");
const src = join(root, "docs/manual");
const outTs = join(here, "../src/manual/manual.gen.ts");
const outMan = join(root, "packaging/man/huysync.7");
export const VERSIONS = ["everyday", "in-depth"];
const LIVE = new Set(["speakers", "spread", "verdict", "lipsync", "mode", "volume"]);

const esc = (s) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
export const slug = (s) =>
  s
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, "-")
    .replace(/^-|-$/g, "");

export function frontMatter(text, file) {
  const m = /^---\n([\s\S]*?)\n---\n/.exec(text);
  if (!m) throw new Error(`${file}: no front matter`);
  const meta = {};
  for (const line of m[1].split("\n")) {
    const kv = /^([a-z]+):\s*(.*)$/.exec(line.trim());
    if (kv) meta[kv[1]] = kv[2].trim();
  }
  for (const k of ["title", "summary", "areas", "order"])
    if (!meta[k]) throw new Error(`${file}: front matter lacks ${k}`);
  return {
    title: meta.title,
    summary: meta.summary,
    areas: meta.areas.split(",").map((a) => a.trim()).filter(Boolean),
    order: Number(meta.order),
    body: text.slice(m[0].length),
  };
}

// Inline Markdown to HTML. Code spans first, so nothing inside them is read as anything else.
export function inline(text, ctx) {
  const parts = text.split(/(`[^`]+`)/g);
  return parts
    .map((p) => {
      if (p.startsWith("`") && p.endsWith("`") && p.length > 1) return `<code>${esc(p.slice(1, -1))}</code>`;
      let s = esc(p);
      s = s.replace(/\[\[([^\]]+)\]\]/g, (_, t) => {
        const key = t.toLowerCase();
        ctx?.terms?.add(key);
        return `<dfn class="m-term" data-term="${esc(key)}" tabindex="0">${t}</dfn>`;
      });
      s = s.replace(/\{live:([a-z]+)\}/g, (_, n) => {
        if (!LIVE.has(n)) throw new Error(`${ctx?.file}: unknown live figure ${n}`);
        return `<span class="m-live" data-live="${n}">…</span>`;
      });
      s = s.replace(/\[([^\]]+)\]\(([^)\s]+)\)/g, (_, label, href) => {
        if (href.startsWith("#")) {
          ctx?.links?.push(href.slice(1));
          return `<a class="m-link" href="${href}" data-topic="${esc(href.slice(1))}">${label}</a>`;
        }
        if (!/^https:\/\//.test(href)) throw new Error(`${ctx?.file}: only https links leave the manual (${href})`);
        return `<a class="m-out" href="${href}" target="_blank" rel="noreferrer">${label}</a>`;
      });
      s = s.replace(/\*\*([^*]+)\*\*/g, "<strong>$1</strong>");
      s = s.replace(/(^|[^*])\*([^*\s][^*]*)\*/g, "$1<em>$2</em>");
      return s;
    })
    .join("");
}

const plainInline = (t) =>
  t
    .replace(/`([^`]+)`/g, "$1")
    .replace(/\[\[([^\]]+)\]\]/g, "$1")
    .replace(/\{live:[a-z]+\}/g, "")
    .replace(/\[([^\]]+)\]\([^)]+\)/g, "$1")
    .replace(/\*\*([^*]+)\*\*/g, "$1")
    .replace(/\*([^*]+)\*/g, "$1");

// Block Markdown to a list of blocks, which both writers walk.
export function blocks(body, file) {
  const lines = body.replace(/\r/g, "").split("\n");
  const out = [];
  let i = 0;
  while (i < lines.length) {
    const line = lines[i];
    if (!line.trim()) {
      i++;
      continue;
    }
    let m;
    if ((m = /^```(\w*)$/.exec(line))) {
      const code = [];
      i++;
      while (i < lines.length && lines[i] !== "```") code.push(lines[i++]);
      if (i >= lines.length) throw new Error(`${file}: unclosed code block`);
      i++;
      out.push({ kind: "code", lang: m[1], text: code.join("\n") });
    } else if ((m = /^(#{2,3}) (.+)$/.exec(line))) {
      out.push({ kind: m[1].length === 2 ? "h2" : "h3", text: m[2].trim() });
      i++;
    } else if ((m = /^:::figure ([a-z-]+)(?: (.+))?:::$/.exec(line))) {
      out.push({ kind: "figure", name: m[1], caption: (m[2] ?? "").trim() });
      i++;
    } else if ((m = /^:::try ([a-z/-]+) (.+):::$/.exec(line))) {
      out.push({ kind: "try", area: m[1], label: m[2].trim() });
      i++;
    } else if ((m = /^> (Tip|Note|Careful): (.*)$/.exec(line))) {
      const text = [m[2]];
      i++;
      while (i < lines.length && /^> /.test(lines[i])) text.push(lines[i++].slice(2));
      out.push({ kind: "callout", tone: m[1].toLowerCase(), text: text.join(" ") });
    } else if (/^\|/.test(line)) {
      const rows = [];
      while (i < lines.length && /^\|/.test(lines[i])) rows.push(lines[i++]);
      const cells = (r) =>
        r
          .replace(/^\||\|$/g, "")
          .split("|")
          .map((c) => c.trim());
      if (rows.length < 2 || !/^\|[\s:|-]+\|$/.test(rows[1])) throw new Error(`${file}: a table needs a --- row`);
      out.push({ kind: "table", head: cells(rows[0]), rows: rows.slice(2).map(cells) });
    } else if (/^(- |\d+\. )/.test(line)) {
      const ordered = /^\d+\. /.test(line);
      const items = [];
      while (i < lines.length && (/^(- |\d+\. )/.test(lines[i]) || /^ {2,}\S/.test(lines[i]))) {
        if (/^ {2,}\S/.test(lines[i])) items[items.length - 1] += ` ${lines[i].trim()}`;
        else items.push(lines[i].replace(/^(- |\d+\. )/, ""));
        i++;
      }
      out.push({ kind: ordered ? "ol" : "ul", items });
    } else {
      const text = [];
      while (
        i < lines.length &&
        lines[i].trim() &&
        !/^(```|#{2,3} |:::try |:::figure |> (Tip|Note|Careful): |\||- |\d+\. )/.test(lines[i])
      )
        text.push(lines[i++].trim());
      out.push({ kind: "p", text: text.join(" ") });
    }
  }
  return out;
}

function toHtml(bs, ctx) {
  return bs
    .map((b) => {
      switch (b.kind) {
        case "h2":
          return `<h2 class="m-h2" id="${ctx.id}--${slug(b.text)}">${inline(b.text, ctx)}</h2>`;
        case "h3":
          return `<h3 class="m-h3" id="${ctx.id}--${slug(b.text)}">${inline(b.text, ctx)}</h3>`;
        case "p":
          return `<p>${inline(b.text, ctx)}</p>`;
        case "ul":
        case "ol":
          return `<${b.kind}>${b.items.map((t) => `<li>${inline(t, ctx)}</li>`).join("")}</${b.kind}>`;
        case "code":
          return `<div class="m-code${b.lang === "sh" ? " m-cmd" : ""}"><pre><code>${esc(b.text)}</code></pre>${
            b.lang === "sh" ? '<button type="button" class="m-copy" data-copy="">Copy</button>' : ""
          }</div>`;
        case "callout": {
          // Each callout has an address of its own, so a reader can put away a tip they have read.
          ctx.callouts = (ctx.callouts ?? 0) + 1;
          const label = b.tone === "careful" ? "Careful" : b.tone === "tip" ? "Tip" : "Note";
          const hide = b.tone === "tip" ? '<button type="button" class="m-callout-x" aria-label="Hide this tip">Hide</button>' : "";
          return `<aside class="m-callout m-tone-${b.tone}" data-callout="${ctx.id}-${ctx.callouts}"><b class="m-callout-label">${label}</b><span class="m-callout-text">${inline(b.text, ctx)}</span>${hide}</aside>`;
        }
        case "figure":
          ctx.figures = [...(ctx.figures ?? []), b.name];
          return `<div class="m-figure" data-figure="${esc(b.name)}">${b.caption ? `<span class="m-figcap">${inline(b.caption, ctx)}</span>` : ""}</div>`;
        case "table":
          return `<div class="m-table"><table><thead><tr>${b.head.map((h) => `<th>${inline(h, ctx)}</th>`).join("")}</tr></thead><tbody>${b.rows
            .map((r) => `<tr>${r.map((c) => `<td>${inline(c, ctx)}</td>`).join("")}</tr>`)
            .join("")}</tbody></table></div>`;
        case "try":
          ctx.tries.push(b.area);
          return `<button type="button" class="m-try" data-area="${esc(b.area)}">${esc(b.label)} <span aria-hidden="true">→</span></button>`;
        default:
          throw new Error(`unknown block ${b.kind}`);
      }
    })
    .join("\n");
}

function toText(bs) {
  return bs
    .map((b) =>
      b.kind === "ul" || b.kind === "ol"
        ? b.items.map(plainInline).join(" ")
        : b.kind === "table"
          ? [...b.head, ...b.rows.flat()].map(plainInline).join(" ")
          : b.kind === "try"
            ? b.label
            : b.kind === "figure"
              ? plainInline(b.caption)
              : plainInline(b.text ?? ""),
    )
    .join(" ")
    .replace(/\s+/g, " ")
    .trim();
}

// roff: escape what troff would read as its own, and say every character outside ASCII by name.
const ROFF_CHARS = { "→": "\\(->", "−": "\\-", "‑": "\\-", "–": "\\(en", "—": "\\(em", "…": "...", "±": "\\(+-", "×": "\\(mu", "“": "\\(lq", "”": "\\(rq", "‘": "\\(oq", "’": "\\(cq", "°": "\\(de" };
const roffChars = (s) =>
  s.replace(/[^\t\n -~\uE000-\uE002]/gu, (c) => ROFF_CHARS[c] ?? `\\[u${c.codePointAt(0).toString(16).toUpperCase().padStart(4, "0")}]`);
const roffText = (s) =>
  roffChars(
    plainInline(s)
      .replace(/\\/g, "\\e")
      .replace(/^([.'])/gm, "\\&$1")
      .replace(/-/g, "\\-"),
  );
const roffInline = (s) =>
  roffText(
    s
      .replace(/`([^`]+)`/g, "\uE000$1\uE002")
      .replace(/\*\*([^*]+)\*\*/g, "\uE001$1\uE002"),
  )
    .replace(/\uE000/g, "\\fB")
    .replace(/\uE001/g, "\\fB")
    .replace(/\uE002/g, "\\fR");

function toRoff(bs) {
  const out = [];
  for (const b of bs) {
    if (b.kind === "h2") out.push(`.SS ${roffText(b.text)}`);
    else if (b.kind === "h3") out.push(`.PP\n\\fI${roffText(b.text)}\\fR`);
    else if (b.kind === "p") out.push(`.PP\n${roffInline(b.text)}`);
    else if (b.kind === "ul" || b.kind === "ol")
      b.items.forEach((t, i) => out.push(`.IP ${b.kind === "ul" ? "\\(bu" : `${i + 1}.`} 3\n${roffInline(t)}`));
    else if (b.kind === "code") out.push(`.PP\n.RS 4\n.nf\n${b.text.split("\n").map((l) => roffText(l) || "\\&").join("\n")}\n.fi\n.RE`);
    else if (b.kind === "callout") out.push(`.PP\n\\fB${b.tone === "careful" ? "Careful" : b.tone === "tip" ? "Tip" : "Note"}:\\fR ${roffInline(b.text)}`);
    else if (b.kind === "table") {
      out.push(".PP");
      for (const r of b.rows) out.push(`.IP "${roffText(r[0]).replace(/"/g, "")}" 4\n${r.slice(1).map(roffInline).join(" \\(em ")}`);
    }
    else if (b.kind === "figure" && b.caption) out.push(`.PP\n\\fI${roffInline(b.caption)}\\fR`);
    // "try" buttons go somewhere in the app; the man page has nowhere to go; a figure moves only there.
  }
  return out.join("\n");
}

// The HTML written above, as a tree the page turns into elements one by one (src/manual/render.tsx), so
// no HTML string is ever inserted into the page. Only what this file writes is read: a small, well-formed
// set of tags.
const TAGS = new Set(["h2", "h3", "p", "ul", "ol", "li", "code", "pre", "div", "aside", "b", "strong", "em", "a", "table", "thead", "tbody", "tr", "th", "td", "button", "span", "dfn"]);
const unesc = (s) => s.replace(/&lt;/g, "<").replace(/&gt;/g, ">").replace(/&quot;/g, '"').replace(/&amp;/g, "&");
export function toNodes(html) {
  const root = ["root", {}];
  const stack = [root];
  const re = /<(\/?)([a-z0-9]+)((?:\s+[a-z-]+="[^"]*")*)\s*>|([^<]+)/g;
  let m;
  while ((m = re.exec(html))) {
    if (m[4] !== undefined) {
      stack.at(-1).push(unesc(m[4]));
    } else if (m[1]) {
      const open = stack.pop();
      if (open[0] !== m[2]) throw new Error(`manual HTML: </${m[2]}> closes <${open[0]}>`);
    } else {
      if (!TAGS.has(m[2])) throw new Error(`manual HTML: <${m[2]}> is not allowed`);
      const attrs = {};
      for (const a of m[3].matchAll(/([a-z-]+)="([^"]*)"/g)) attrs[a[1]] = unesc(a[2]);
      const node = [m[2], attrs];
      stack.at(-1).push(node);
      stack.push(node);
    }
  }
  if (stack.length !== 1) throw new Error(`manual HTML: <${stack.at(-1)[0]}> is not closed`);
  return root.slice(2);
}

export function build() {
  const topics = {};
  const glossary = {};
  const problems = [];
  for (const v of VERSIONS) {
    const dir = join(src, v);
    topics[v] = readdirSync(dir)
      .filter((f) => f.endsWith(".md"))
      .map((f) => {
        const id = f.slice(0, -3);
        const file = `docs/manual/${v}/${f}`;
        const fm = frontMatter(readFileSync(join(dir, f), "utf8"), file);
        const bs = blocks(fm.body, file);
        const ctx = { id, file, links: [], tries: [], terms: new Set() };
        const html = toHtml(bs, ctx);
        if (id === "glossary" && v === "everyday") {
          for (const b of bs)
            if (b.kind === "ul")
              for (const item of b.items) {
                const m = /^\*\*([^*]+)\*\*:\s*(.+)$/.exec(item);
                if (m) glossary[m[1].toLowerCase()] = plainInline(m[2]);
              }
        }
        return {
          id,
          title: fm.title,
          summary: fm.summary,
          areas: fm.areas,
          order: fm.order,
          html,
          text: toText(bs),
          headings: bs.filter((b) => b.kind === "h2").map((b) => ({ id: `${id}--${slug(b.text)}`, text: plainInline(b.text) })),
          roff: toRoff(bs),
          links: ctx.links,
          tries: ctx.tries,
          terms: [...ctx.terms],
        };
      })
      .sort((a, b) => a.order - b.order || a.id.localeCompare(b.id));
  }
  // Every link goes to a topic that exists (in the same version), every term is in the glossary.
  for (const v of VERSIONS) {
    const ids = new Set(topics[v].map((t) => t.id));
    for (const t of topics[v]) {
      for (const l of t.links) if (!ids.has(l.split("/")[0])) problems.push(`${v}/${t.id}: link to #${l}, no such topic`);
      for (const term of t.terms) if (!glossary[term]) problems.push(`${v}/${t.id}: [[${term}]] is not in the glossary`);
    }
  }
  if (problems.length) throw new Error(problems.join("\n"));
  return { topics, glossary };
}

function writeTs({ topics, glossary }) {
  const slim = Object.fromEntries(
    VERSIONS.map((v) => [
      v,
      topics[v].map((t) => ({
        id: t.id,
        title: t.title,
        summary: t.summary,
        areas: t.areas,
        order: t.order,
        nodes: toNodes(t.html),
        headings: t.headings,
        tries: t.tries,
      })),
    ]),
  );
  return `// Generated by scripts/gen-manual.mjs from docs/manual: do not edit by hand.
export type ManualVersion = ${VERSIONS.map((v) => JSON.stringify(v)).join(" | ")};
export type ManualNode = string | [string, Record<string, string>, ...ManualNode[]];
export interface ManualTopic {
  id: string;
  title: string;
  summary: string;
  areas: string[];
  order: number;
  nodes: ManualNode[];
  headings: { id: string; text: string }[];
  tries: string[];
}
export const MANUAL: Record<ManualVersion, ManualTopic[]> = ${JSON.stringify(slim, null, 1)};
export const GLOSSARY: Record<string, string> = ${JSON.stringify(glossary, null, 1)};
`;
}

function writeMan({ topics }) {
  const parts = [
    `.\\" Generated by apps/webui/scripts/gen-manual.mjs from docs/manual: do not edit by hand.`,
    `.TH HUYSYNC 7 "" "HuygenSync" "HuygenSync manual"`,
    `.SH NAME`,
    `huysync \\- play one sound on many speakers, in time: the manual`,
    `.SH DESCRIPTION`,
    `.PP`,
    `HuygenSync plays one stream on several speakers at once and keeps them in time: Bluetooth speakers of different brands, built\\-in speakers, the headphone jack, HDMI and USB outputs. The manual comes in two versions: \\fBEVERYDAY\\fR, for using it, and \\fBIN DEPTH\\fR, for how it works and the command line. The same manual is in the web interface (the ? in each page's header, or /manual).`,
  ];
  for (const v of VERSIONS) {
    parts.push(`.SH ${v === "everyday" ? "EVERYDAY" : "IN DEPTH"}`);
    for (const t of topics[v]) {
      parts.push(`.SS ${roffText(t.title)}`, `.PP`, `\\fI${roffText(t.summary)}\\fR`, t.roff);
    }
  }
  parts.push(`.SH SEE ALSO`, `.BR huysyncd (1),`, `.BR huysyncctl (1)`);
  return `${parts.join("\n")}\n`;
}

const isMain = process.argv[1] && fileURLToPath(import.meta.url) === process.argv[1];
if (isMain) {
  const m = build();
  const ts = writeTs(m);
  const man = writeMan(m);
  if (process.argv.includes("--check")) {
    const stale = [];
    if (!existsSync(outTs) || readFileSync(outTs, "utf8") !== ts) stale.push("src/manual/manual.gen.ts");
    if (!existsSync(outMan) || readFileSync(outMan, "utf8") !== man) stale.push("packaging/man/huysync.7");
    if (stale.length) {
      console.error(`gen-manual: out of date: ${stale.join(", ")} (run npm run gen)`);
      process.exit(1);
    }
  } else {
    writeFileSync(outTs, ts);
    writeFileSync(outMan, man);
    console.log(`gen-manual: ${VERSIONS.map((v) => `${m.topics[v].length} ${v}`).join(", ")} topics`);
  }
}
