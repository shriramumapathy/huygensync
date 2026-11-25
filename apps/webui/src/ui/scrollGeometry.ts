// The drawn scrollbar's arithmetic (ui/Scrollbars.tsx), apart from the page so it can be tested.

export interface Thumb {
  /** Length of the thumb along its track, px. */
  size: number;
  /** Distance of the thumb from the start of its track, px. */
  offset: number;
}

/** Where the thumb is for an area scrolled `pos` px, showing `client` px of `content`, on a track `track` px
 * long; null when there is nothing to scroll. The thumb is never shorter than `min`. */
export function thumbGeometry(pos: number, client: number, content: number, track: number, min = 32): Thumb | null {
  if (content <= client + 1 || track <= 0) return null;
  const size = Math.min(track, Math.max(min, (client / content) * track));
  const range = content - client;
  const t = Math.min(1, Math.max(0, pos / range));
  return { size, offset: t * (track - size) };
}

/** How far the area scrolls when its thumb is dragged `delta` px. */
export function scrollForDrag(delta: number, client: number, content: number, track: number, size: number): number {
  const free = track - size;
  if (free <= 0) return 0;
  return (delta * (content - client)) / free;
}

/** The label of the part being read: the last whose top has reached `line` (all positions in one frame). */
export function labelAt(marks: { top: number; label: string }[], line: number): string {
  let at = marks[0]?.label ?? "";
  for (const m of marks) if (m.top <= line) at = m.label;
  return at;
}

/** Where each labelled part starts along the track, for the faint notches beside it. */
export function notchAt(contentTop: number, content: number, track: number): number {
  return content > 0 ? Math.min(track, Math.max(0, (contentTop / content) * track)) : 0;
}
