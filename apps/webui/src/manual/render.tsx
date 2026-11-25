// The manual's element tree (manual.gen.ts) as React elements, one by one: no HTML string is inserted,
// and only these tags and attributes are drawn, whatever the tree holds. Text is text.
import { createElement, type ReactNode } from "react";

import type { ManualNode } from "./manual.gen";

const TAGS = new Set(["h2", "h3", "p", "ul", "ol", "li", "code", "pre", "div", "aside", "b", "strong", "em", "a", "table", "thead", "tbody", "tr", "th", "td", "button", "span", "dfn"]);
const ATTRS: Record<string, string> = {
  class: "className",
  id: "id",
  href: "href",
  target: "target",
  rel: "rel",
  type: "type",
  tabindex: "tabIndex",
};

function props(attrs: Record<string, string>, key: string): Record<string, unknown> {
  const out: Record<string, unknown> = { key };
  for (const [k, v] of Object.entries(attrs)) {
    if (k.startsWith("data-")) out[k] = v;
    else if (ATTRS[k]) out[ATTRS[k]] = k === "tabindex" ? Number(v) : v;
    // anything else is dropped
  }
  if (attrs.href && !/^(#|https:\/\/)/.test(attrs.href)) delete out.href;
  return out;
}

export function renderNodes(nodes: ManualNode[], prefix = "n"): ReactNode[] {
  return nodes.map((n, i) => {
    const key = `${prefix}${i}`;
    if (typeof n === "string") return n;
    const [tag, attrs, ...kids] = n;
    if (!TAGS.has(tag)) return null;
    return createElement(tag, props(attrs, key), ...renderNodes(kids, `${key}.`));
  });
}
