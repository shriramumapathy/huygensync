import { createElement, type ReactElement } from "react";
import { markTree, type MarkMotion, type MarkNode } from "./mark";

// The mark (ui/mark.ts) as elements. Shown, it plays its intro once (the pendulums falling into step) and
// then swings; still when motion is reduced (the stylesheet hides the animations).
const camel = (k: string) => k.replace(/-(\w)/g, (_, c: string) => c.toUpperCase());

function render(node: MarkNode, key?: number): ReactElement {
  const props: Record<string, unknown> = { key };
  for (const [k, v] of Object.entries(node.attrs)) props[camel(k)] = v;
  return createElement(node.tag, props, ...(node.children ?? []).map((c, i) => render(c, i)));
}

const TREES = new Map<MarkMotion, MarkNode>();
function tree(motion: MarkMotion): MarkNode {
  let t = TREES.get(motion);
  if (!t) {
    t = markTree({ colors: { ink: "currentColor", accent: "var(--g-acc)" }, motion });
    TREES.set(motion, t);
  }
  return t;
}

export function BrandMark({ size = 24, motion = "intro" }: { size?: number; motion?: MarkMotion }) {
  const t = tree(motion);
  return (
    <svg
      className="g-mark"
      viewBox={String(t.attrs.viewBox)}
      width={size}
      height={size}
      aria-hidden="true"
      style={{ display: "block", overflow: "visible" }}
    >
      {(t.children ?? []).map((c, i) => render(c, i))}
    </svg>
  );
}
