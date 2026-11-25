// The toast stack's rules, apart from drawing it, so they can be tested with plain numbers.
//
// - Newest first. A notice with the key of one already shown replaces it in place and comes to the front
//   (its text changes; it is not a second toast). Without a key, the same words and tone count as the same.
// - Each toast has a deadline: 3 s, 6 s when it can be undone, 8 s for a warning or an error.
// - While the stack is held open (pointer over it, focus in it, tapped open), time stops for every toast:
//   on release the deadlines move on by however long it was held.
// - At most MAX are kept; older ones go.

export interface ToastNotice {
  text: string;
  tone: "info" | "warning" | "error" | "success";
  undo?: () => void;
  key?: string;
}

export interface Toast extends ToastNotice {
  id: number;
  key: string;
  /** Goes up each time a same-key notice replaces the text, so the text can animate the change. */
  version: number;
  deadline: number;
}

export const MAX = 5;

export function lifetime(n: ToastNotice): number {
  if (n.tone === "error" || n.tone === "warning") return 8000;
  return n.undo ? 6000 : 3000;
}

export function push(list: Toast[], n: ToastNotice, now: number, id: number): Toast[] {
  const key = n.key ?? `${n.tone}\u0000${n.text}`;
  const old = list.find((t) => t.key === key);
  const next: Toast = {
    ...n,
    key,
    id: old?.id ?? id,
    version: old ? old.version + 1 : 0,
    deadline: now + lifetime(n),
  };
  return [next, ...list.filter((t) => t.key !== key)].slice(0, MAX);
}

export function expire(list: Toast[], now: number): Toast[] {
  const left = list.filter((t) => t.deadline > now);
  return left.length === list.length ? list : left;
}

/** After the stack was held for `ms`, every deadline moves on by that much. */
export function shift(list: Toast[], ms: number): Toast[] {
  return ms > 0 ? list.map((t) => ({ ...t, deadline: t.deadline + ms })) : list;
}

export function next(list: Toast[]): number | null {
  return list.length ? Math.min(...list.map((t) => t.deadline)) : null;
}

/** Where each toast sits. Collapsed: the newest in front, the next two peeking above it a little smaller,
 * the rest hidden behind. Open: one above the other. `heights` are the toasts' own heights, newest first. */
export function layout(heights: number[], open: boolean, gap = 8, peek = 9): { y: number; scale: number; shown: boolean }[] {
  const front = heights[0] ?? 0;
  let above = 0;
  return heights.map((h, i) => {
    if (open) {
      const y = -above;
      above += h + gap;
      return { y, scale: 1, shown: true };
    }
    // Collapsed, a toast behind is lined up by its top edge with the front one's, then lifted a little.
    return { y: -(front - h) - peek * Math.min(i, 2), scale: 1 - 0.05 * Math.min(i, 2), shown: i < 3 };
  });
}
