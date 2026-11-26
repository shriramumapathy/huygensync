// Applies the look to the page: every token as a CSS variable on <html>, the mode, how frosted the glass
// is, whether the sidebar is open, reduced motion, and how dense the tables are. The viewer's choices are
// remembered in this browser only (a convenience; nothing breaks without them). Mode 'auto' follows the
// system's light or dark setting as it changes; reduced motion also follows the system's.
import {
  createContext,
  useContext,
  useEffect,
  useLayoutEffect,
  useMemo,
  useState,
  type ReactNode,
} from "react";

import { onShellSystem, themeMessage, webview, type ShellSystem } from "../api/bridge";
import {
  ACCENT_IDS,
  cssVar,
  resolveMode,
  theme as makeTheme,
  type AccentId,
  type ModeChoice,
  type Theme,
} from "./themes";

export type Density = "comfortable" | "compact";

interface Saved {
  mode: ModeChoice;
  accent: AccentId;
  frost: number;
  sidebar: boolean;
  reduceMotion: boolean;
  density: Density;
  // Inside the Windows app: take Windows' own accent colour instead of the accent chosen above.
  windowsAccent: boolean;
}

interface Appearance extends Saved {
  theme: Theme;
  // What the Windows app says about its window (its accent, Mica); null in a browser.
  shell: ShellSystem | null;
  set(patch: Partial<Saved>): void;
}

const Ctx = createContext<Appearance | null>(null);
const KEY = "huysync.look";
const DEFAULTS: Saved = {
  mode: "auto",
  accent: "sand",
  frost: 50,
  sidebar: true,
  reduceMotion: false,
  density: "comfortable",
  windowsAccent: false,
};

function load(): Saved {
  try {
    const raw = JSON.parse(
      localStorage.getItem(KEY) ?? "null",
    ) as Partial<Saved> | null;
    if (!raw) return DEFAULTS;
    return {
      mode: raw.mode === "dark" || raw.mode === "light" ? raw.mode : "auto",
      accent:
        raw.accent && ACCENT_IDS.includes(raw.accent)
          ? raw.accent
          : DEFAULTS.accent,
      frost:
        typeof raw.frost === "number" && raw.frost >= 0 && raw.frost <= 100
          ? raw.frost
          : DEFAULTS.frost,
      sidebar: raw.sidebar !== false,
      reduceMotion: raw.reduceMotion === true,
      density: raw.density === "compact" ? "compact" : "comfortable",
      windowsAccent: raw.windowsAccent === true,
    };
  } catch {
    return DEFAULTS;
  }
}

function media(q: string, fallback: boolean): boolean {
  try {
    return window.matchMedia(q).matches;
  } catch {
    return fallback;
  }
}

function useMedia(q: string, fallback: boolean): boolean {
  const [on, setOn] = useState(() => media(q, fallback));
  useEffect(() => {
    let mq: MediaQueryList | null = null;
    try {
      mq = window.matchMedia(q);
    } catch {
      return;
    }
    const f = (e: MediaQueryListEvent) => setOn(e.matches);
    mq.addEventListener("change", f);
    return () => mq?.removeEventListener("change", f);
  }, [q]);
  return on;
}

export function ThemeProvider({ children }: { children: ReactNode }) {
  const [saved, setSaved] = useState<Saved>(load);
  const systemDark = useMedia("(prefers-color-scheme: dark)", true);
  const systemCalm = useMedia("(prefers-reduced-motion: reduce)", false);
  const mode = resolveMode(saved.mode, systemDark);
  const [shell, setShell] = useState<ShellSystem | null>(null);
  useEffect(() => onShellSystem(setShell), []);
  const systemAccent = saved.windowsAccent && shell?.accent ? shell.accent : undefined;
  const theme = useMemo(
    () => makeTheme(mode, saved.accent, saved.frost, systemAccent),
    [mode, saved.accent, saved.frost, systemAccent],
  );

  // A layout effect: it runs before any passive effect, so canvases redraw with the new colours.
  useLayoutEffect(() => {
    const root = document.documentElement;
    for (const [k, v] of Object.entries(theme.vars))
      root.style.setProperty(cssVar(k), v);
    root.style.colorScheme = mode;
    root.dataset.scheme = mode;
    root.dataset.accent = saved.accent;
    root.dataset.density = saved.density;
    root.dataset.motion = saved.reduceMotion || systemCalm ? "reduced" : "full";
    // Mica behind the page (the Windows app on Windows 11): the page's own ground steps aside for it.
    if (shell?.mica) root.dataset.shell = "mica";
    else delete root.dataset.shell;
    // Inside the Windows app: its title bar follows the mode.
    webview()?.postMessage(themeMessage(mode, theme.wallBase, theme.vars.ink!));
    try {
      localStorage.setItem(KEY, JSON.stringify(saved));
    } catch {
      // A private window: the choice lasts for this page only.
    }
  }, [theme, mode, saved, systemCalm, shell]);

  const value = useMemo<Appearance>(
    () => ({
      ...saved,
      theme,
      shell,
      set: (patch) => setSaved((s) => ({ ...s, ...patch })),
    }),
    [saved, theme, shell],
  );
  return <Ctx.Provider value={value}>{children}</Ctx.Provider>;
}

export function useAppearance(): Appearance {
  const a = useContext(Ctx);
  if (!a) throw new Error("useAppearance outside ThemeProvider");
  return a;
}
