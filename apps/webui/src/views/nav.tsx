// Which area is shown, for the screens that send you elsewhere ("Tune by ear" on Home, say).
//
// A page can also make the header's command bar its own search (usePageSearch): the bar then says what it
// searches, every keystroke reaches the page (Speakers filters its list as you type), and the page's own
// matches lead the suggestions, above the areas and the API's methods. One search box per page, in one
// place, instead of a second one in the page.
import { createContext, useContext, useEffect, useRef } from "react";

export const NavContext = createContext<(area: string) => void>(() => {});
export const useNav = () => useContext(NavContext);

export interface PageSuggestion {
  key: string;
  label: string;
  about: string;
  pick(): void;
}

export interface PageSearch {
  /** The bar's placeholder while the page is shown. */
  placeholder: string;
  /** The heading over the page's suggestions ("Speakers"). */
  group: string;
  onQuery(q: string): void;
  suggest(q: string): PageSuggestion[];
  /** Set by the command bar: empties it (and so the page's query), for a "Clear" on the page. */
  attach?(clear: () => void): void;
}

export const PageSearchContext = createContext<(s: PageSearch | null) => void>(() => {});

/** Makes the command bar this page's search while the page is shown. Returns a way to empty it. */
export function usePageSearch(spec: PageSearch): { clear(): void } {
  const set = useContext(PageSearchContext);
  const live = useRef(spec);
  const clearer = useRef<(() => void) | null>(null);
  useEffect(() => {
    live.current = spec;
  });
  const { placeholder, group } = spec;
  useEffect(() => {
    set({
      placeholder,
      group,
      onQuery: (q) => live.current.onQuery(q),
      suggest: (q) => live.current.suggest(q),
      attach: (fn) => {
        clearer.current = fn;
      },
    });
    return () => set(null);
  }, [set, placeholder, group]);
  return { clear: () => clearer.current?.() };
}

/** A page's own sections, drawn in the app's sidebar under the page's item (Settings), so the app has one
 * column of navigation instead of two side by side. `current` is the section being read. */
export interface SubNav {
  items: [string, string][];
  current: string;
  go(id: string): void;
}

export const SubNavContext = createContext<(s: SubNav | null) => void>(() => {});

/** Shows these sections in the sidebar while the page is shown. */
export function useSubNav(items: [string, string][], current: string, go: (id: string) => void): void {
  const set = useContext(SubNavContext);
  const goRef = useRef(go);
  useEffect(() => {
    goRef.current = go;
  });
  useEffect(() => {
    set({ items, current, go: (id) => goRef.current(id) });
  }, [set, items, current]);
  useEffect(() => () => set(null), [set]);
}

/** Where in the app the reader is, finer than the area (Sound's tab, Settings' section): the "?" opens the
 * manual there. */
export const HelpAreaContext = createContext<(area: string | null) => void>(() => {});

export function useHelpArea(area: string): void {
  const set = useContext(HelpAreaContext);
  useEffect(() => {
    set(area);
  }, [set, area]);
  useEffect(() => () => set(null), [set]);
}
