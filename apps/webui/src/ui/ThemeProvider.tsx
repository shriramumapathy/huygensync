// Applies a Glaze theme to the page: every token as a CSS variable on <html>, plus how much glass and how
// dense the rows are. The viewer's choice is remembered in this browser only (a convenience; nothing breaks
// without it). 'auto' follows the system's light or dark setting as it changes.
import { createContext, useContext, useEffect, useLayoutEffect, useMemo, useState, type ReactNode } from 'react';

import { themeMessage, webview } from '../api/bridge';
import { THEMES, cssVar, resolveTheme, type Theme, type ThemeChoice } from './themes';

export type Glass = 'full' | 'reduced' | 'off';
export type Density = 'comfortable' | 'compact';

interface Appearance {
  choice: ThemeChoice;
  theme: Theme;
  glass: Glass;
  density: Density;
  setChoice(c: ThemeChoice): void;
  setGlass(g: Glass): void;
  setDensity(d: Density): void;
}

const Ctx = createContext<Appearance | null>(null);
const KEY = 'huysync.appearance';

function load(): { choice: ThemeChoice; glass: Glass; density: Density } {
  const fallback = { choice: 'auto' as ThemeChoice, glass: 'full' as Glass, density: 'comfortable' as Density };
  try {
    const raw = JSON.parse(localStorage.getItem(KEY) ?? 'null') as Partial<typeof fallback> | null;
    if (!raw) return fallback;
    return {
      choice: raw.choice === 'auto' || (raw.choice && raw.choice in THEMES) ? raw.choice : fallback.choice,
      glass: raw.glass === 'reduced' || raw.glass === 'off' ? raw.glass : 'full',
      density: raw.density === 'compact' ? 'compact' : 'comfortable',
    };
  } catch {
    return fallback;
  }
}

function systemDark(): boolean {
  try {
    return window.matchMedia('(prefers-color-scheme: dark)').matches;
  } catch {
    return true;
  }
}

export function ThemeProvider({ children }: { children: ReactNode }) {
  const [saved] = useState(load);
  const [choice, setChoice] = useState<ThemeChoice>(saved.choice);
  const [glass, setGlass] = useState<Glass>(saved.glass);
  const [density, setDensity] = useState<Density>(saved.density);
  const [dark, setDark] = useState(systemDark);

  useEffect(() => {
    let mq: MediaQueryList | null = null;
    try {
      mq = window.matchMedia('(prefers-color-scheme: dark)');
    } catch {
      return;
    }
    const on = (e: MediaQueryListEvent) => setDark(e.matches);
    mq.addEventListener('change', on);
    return () => mq?.removeEventListener('change', on);
  }, []);

  const theme = resolveTheme(choice, dark);

  // A layout effect: it runs before any passive effect, so canvases redraw with the new colours.
  useLayoutEffect(() => {
    const root = document.documentElement;
    for (const [k, v] of Object.entries(theme.vars)) root.style.setProperty(cssVar(k), v);
    // Less glass: the chrome takes the solid variant, and nothing behind it is blurred.
    root.style.setProperty('--g-chrome', glass === 'full' ? theme.vars.glass : theme.vars.glassSolid);
    root.style.setProperty('--g-blur', glass === 'full' ? 'blur(24px) saturate(160%)' : 'none');
    root.style.colorScheme = theme.scheme;
    root.dataset.theme = theme.id;
    root.dataset.scheme = theme.scheme;
    root.dataset.glass = glass;
    root.dataset.density = density;
    // Inside the Windows app: its title bar follows the theme.
    webview()?.postMessage(themeMessage(theme.scheme, theme.wallBase, theme.vars.text));
    try {
      localStorage.setItem(KEY, JSON.stringify({ choice, glass, density }));
    } catch {
      // A private window: the choice lasts for this page only.
    }
  }, [theme, glass, density, choice]);

  const value = useMemo(
    () => ({ choice, theme, glass, density, setChoice, setGlass, setDensity }),
    [choice, theme, glass, density],
  );
  return <Ctx.Provider value={value}>{children}</Ctx.Provider>;
}

export function useAppearance(): Appearance {
  const a = useContext(Ctx);
  if (!a) throw new Error('useAppearance outside ThemeProvider');
  return a;
}
