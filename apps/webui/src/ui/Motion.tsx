// Small pieces of motion the screens share. All of them are transforms and opacity only, and all of them
// settle at once under reduced motion (styles.css turns their transitions off).
import { useEffect, useRef, useState } from "react";

/** A figure whose digits roll to their new value, so a changing number reads as a change, not a flicker.
 * The text is also there whole for assistive technology. */
export function RollingNumber({ text, className }: { text: string; className?: string }) {
  return (
    <span className={`g-roll${className ? ` ${className}` : ""}`} aria-label={text} role="img">
      {text.split("").map((ch, i) => {
        const d = "0123456789".indexOf(ch);
        if (d < 0)
          return (
            <span key={`s${i}`} className="g-roll-static" aria-hidden="true">
              {ch}
            </span>
          );
        return (
          <span key={`d${text.length - i}`} className="g-roll-digit" aria-hidden="true">
            <span className="g-roll-col" style={{ transform: `translateY(-${d}em)` }}>
              {"0123456789".split("").map((c) => (
                <span key={c}>{c}</span>
              ))}
            </span>
          </span>
        );
      })}
    </span>
  );
}

/** Which keys arrived: none on the first list that has anything (that is what was already there). */
export function arrivals(before: string[], now: string[], seeded: boolean): string[] {
  if (!seeded) return [];
  const had = new Set(before);
  return now.filter((k) => !had.has(k));
}

export interface Present<T> {
  item: T;
  key: string;
  /** "in" for its first moments, "out" while it leaves, "" otherwise: a class to animate by. */
  phase: "in" | "out" | "";
}

/** A list whose items stay a moment after they are gone, so a leaving row can close instead of vanishing,
 * and whose new items are marked so they can open and glow once. Only a change in the set of keys starts
 * anything; the items' own data is always the latest.
 *
 * The first list that has anything in it is what was already there, not arrivals: a screen that mounts
 * empty and then loads its list (every visit to Speakers) must not light up every row. Only items that
 * join after that are marked "in". */
export function usePresence<T>(items: T[], keyOf: (t: T) => string, leaveMs = 320, enterMs = 1600): Present<T>[] {
  const sig = items.map(keyOf).join("\u0000");
  const [st, setSt] = useState<{ order: string[]; phase: Record<string, "in" | "out">; ghosts: Record<string, T> }>(
    () => ({ order: items.map(keyOf), phase: {}, ghosts: {} }),
  );
  const prevItems = useRef(items);
  const prevSig = useRef(sig);
  const seeded = useRef(items.length > 0);
  const keyRef = useRef(keyOf);
  useEffect(() => {
    if (prevSig.current === sig) return;
    prevSig.current = sig;
    const key = keyRef.current;
    const now = sig ? sig.split("\u0000") : [];
    const present = new Set(now);
    const leaving = prevItems.current.filter((t) => !present.has(key(t)));
    const entered = arrivals(prevItems.current.map(key), now, seeded.current);
    if (now.length) seeded.current = true;
    setSt((p) => {
      const order = [...now];
      p.order.forEach((k, i) => {
        if (!present.has(k)) order.splice(Math.min(i, order.length), 0, k);
      });
      const phase = { ...p.phase };
      const ghosts = { ...p.ghosts };
      entered.forEach((k) => (phase[k] = "in"));
      leaving.forEach((t) => {
        phase[key(t)] = "out";
        ghosts[key(t)] = t;
      });
      return { order, phase, ghosts };
    });
    const gone = new Set(leaving.map(key));
    // Not cancelled by a newer change: each change finishes its own rows, however quickly the next comes.
    setTimeout(
      () =>
        setSt((p) => {
          const phase = { ...p.phase };
          const ghosts = { ...p.ghosts };
          gone.forEach((k) => {
            delete phase[k];
            delete ghosts[k];
          });
          return { order: p.order.filter((k) => !gone.has(k) || present.has(k)), phase, ghosts };
        }),
      leaveMs,
    );
    setTimeout(
      () =>
        setSt((p) => {
          const phase = { ...p.phase };
          entered.forEach((k) => {
            if (phase[k] === "in") delete phase[k];
          });
          return { ...p, phase };
        }),
      enterMs,
    );
  }, [sig, leaveMs, enterMs]);
  useEffect(() => {
    prevItems.current = items;
    keyRef.current = keyOf;
  });
  const byKey = new Map(items.map((t) => [keyOf(t), t]));
  const order = st.order.filter((k) => byKey.has(k) || st.ghosts[k] !== undefined);
  byKey.forEach((_, k) => {
    if (!order.includes(k)) order.push(k);
  });
  return order.map((k) => ({ item: (byKey.get(k) ?? st.ghosts[k])!, key: k, phase: st.phase[k] ?? "" }));
}
