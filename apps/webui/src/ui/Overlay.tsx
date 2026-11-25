// Things that float over the page: a tooltip, a menu behind a button, and a sheet for details on a narrow
// screen. Each is keyboard-complete: Escape closes, focus goes in and comes back, and a menu's items are
// reached with the arrow keys.
import { useEffect, useId, useRef, useState, type ReactNode } from "react";
import { createPortal } from "react-dom";

/** A short label shown on hover and on keyboard focus, for an icon-only control. */
export function Tooltip({ text, children }: { text: string; children: ReactNode }) {
  const id = useId();
  return (
    <span className="g-tip-host" aria-describedby={id}>
      {children}
      <span role="tooltip" id={id} className="g-tip">
        {text}
      </span>
    </span>
  );
}

export interface MenuItem {
  label: string;
  onSelect: () => void;
  danger?: boolean;
  hint?: string;
}

/** A button that opens a list of actions. */
export function Menu({ label, items, icon }: { label: string; items: MenuItem[]; icon?: ReactNode }) {
  const [open, setOpen] = useState(false);
  const button = useRef<HTMLButtonElement>(null);
  const list = useRef<HTMLDivElement>(null);
  const id = useId();
  useEffect(() => {
    if (!open) return;
    list.current?.querySelector<HTMLButtonElement>("button")?.focus();
    const away = (e: PointerEvent) => {
      if (!list.current?.contains(e.target as Node) && !button.current?.contains(e.target as Node)) setOpen(false);
    };
    window.addEventListener("pointerdown", away);
    return () => window.removeEventListener("pointerdown", away);
  }, [open]);
  const close = () => {
    setOpen(false);
    button.current?.focus();
  };
  return (
    <span className="g-menu-host">
      <button
        ref={button}
        type="button"
        className="g-btn g-btn-ghost g-btn-sm"
        aria-haspopup="menu"
        aria-expanded={open}
        aria-controls={id}
        onClick={() => setOpen(!open)}
      >
        {icon ?? label}
      </button>
      {open && (
        <div
          ref={list}
          id={id}
          className="g-menu"
          role="menu"
          aria-label={label}
          onKeyDown={(e) => {
            const all = [...(list.current?.querySelectorAll<HTMLButtonElement>("button") ?? [])];
            const at = all.indexOf(document.activeElement as HTMLButtonElement);
            if (e.key === "Escape") close();
            else if (e.key === "ArrowDown") all[(at + 1) % all.length]?.focus();
            else if (e.key === "ArrowUp") all[(at - 1 + all.length) % all.length]?.focus();
            else return;
            e.preventDefault();
          }}
        >
          {items.map((it) => (
            <button
              key={it.label}
              type="button"
              role="menuitem"
              className={`g-menu-item${it.danger ? " g-danger" : ""}`}
              onClick={() => {
                close();
                it.onSelect();
              }}
            >
              <span>{it.label}</span>
              {it.hint && <kbd>{it.hint}</kbd>}
            </button>
          ))}
        </div>
      )}
    </span>
  );
}

/** A panel that slides up from the bottom over a scrim: details on a narrow screen. It is drawn at the end of
 * the page's body, outside the screen that opened it: a fixed panel inside an element that is being
 * animated (a card rising into view) would be fixed to that element instead of to the window. */
export function Sheet({ title, onClose, children }: { title: string; onClose: () => void; children: ReactNode }) {
  const panel = useRef<HTMLDivElement>(null);
  const closeRef = useRef(onClose);
  useEffect(() => {
    closeRef.current = onClose;
  });
  // Once, when it opens: focus goes in, Escape closes, and focus goes back where it was when it closes.
  useEffect(() => {
    const back = document.activeElement as HTMLElement | null;
    panel.current?.focus();
    const esc = (e: KeyboardEvent) => {
      if (e.key === "Escape") closeRef.current();
    };
    window.addEventListener("keydown", esc);
    return () => {
      window.removeEventListener("keydown", esc);
      back?.focus?.();
    };
  }, []);
  return createPortal(
    <>
      <div className="g-scrim" onClick={onClose} aria-hidden="true" />
      <div ref={panel} className="g-sheet" role="dialog" aria-modal="true" aria-label={title} tabIndex={-1}>
        <div className="g-sheet-grab" aria-hidden="true" />
        <div className="g-sheet-head">
          <h3 className="g-h g-h3">{title}</h3>
          <button type="button" className="g-icon-btn" aria-label="Close" onClick={onClose}>
            ×
          </button>
        </div>
        {children}
      </div>
    </>,
    document.body,
  );
}
