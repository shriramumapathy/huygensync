// Glaze themes. A theme is the whole environment: the wallpaper, the glass of the chrome (sidebar,
// toolbar, popovers), the near-solid material under content, the text levels, one accent, and the state
// colours re-tuned for its contrast. Every value here becomes a CSS variable (--g-<name>) on the root; the
// stylesheet uses nothing else. themes.test.ts checks the contrast of each theme's text on its material.

export type ThemeId = 'dusk' | 'porcelain' | 'graphite' | 'moss' | 'ember' | 'sand';
export type ThemeChoice = ThemeId | 'auto';

export interface Theme {
  id: ThemeId;
  name: string;
  scheme: 'dark' | 'light';
  // For the contrast test: the wallpaper's base and its strongest tint, the two extremes under material.
  wallBase: string;
  wallPeak: string;
  vars: {
    wall: string;
    glass: string;
    glassSolid: string;
    mat: string;
    raised: string;
    line: string;
    line2: string;
    hi: string;
    text: string;
    text2: string;
    text3: string;
    accent: string;
    accentSoft: string;
    onAccent: string;
    ok: string;
    okSoft: string;
    warn: string;
    warnSoft: string;
    bad: string;
    badSoft: string;
    ctrl: string;
    ctrlHover: string;
    track: string;
    seg: string;
    field: string;
    shadow: string;
    s1: string;
    s2: string;
    s3: string;
    s4: string;
    s5: string;
    s6: string;
  };
}

const darkCommon = {
  hi: 'rgba(255,255,255,0.10)',
  line: 'rgba(255,255,255,0.09)',
  line2: 'rgba(255,255,255,0.16)',
  ctrl: 'rgba(255,255,255,0.07)',
  ctrlHover: 'rgba(255,255,255,0.12)',
  track: 'rgba(255,255,255,0.13)',
  seg: 'rgba(255,255,255,0.15)',
  field: 'rgba(255,255,255,0.06)',
  shadow: '0 24px 48px rgba(0,0,0,0.45)',
};

const lightCommon = {
  hi: 'rgba(255,255,255,0.90)',
  ctrlHover: 'rgba(15,20,40,0.08)',
  seg: '#FFFFFF',
  field: 'rgba(15,20,40,0.035)',
  shadow: '0 18px 40px rgba(20,24,40,0.16)',
};

export const THEMES: Record<ThemeId, Theme> = {
  dusk: {
    id: 'dusk',
    name: 'Dusk',
    scheme: 'dark',
    wallBase: '#07080D',
    wallPeak: '#3A2A78',
    vars: {
      ...darkCommon,
      wall: 'radial-gradient(60% 55% at 12% 6%, #3A2A78 0%, transparent 60%), radial-gradient(50% 50% at 92% 14%, #0F4C6E 0%, transparent 60%), radial-gradient(60% 55% at 60% 100%, #5A1E48 0%, transparent 60%), #07080D',
      glass: 'rgba(20,22,34,0.55)',
      glassSolid: 'rgba(22,24,36,0.97)',
      mat: 'rgba(14,15,24,0.78)',
      raised: 'rgba(30,32,48,0.92)',
      text: '#F2F3F8',
      text2: '#B9BDCC',
      text3: '#9398AC',
      accent: '#A5B8FF',
      accentSoft: 'rgba(165,184,255,0.16)',
      onAccent: '#0B0D18',
      ok: '#5BE49B',
      okSoft: 'rgba(91,228,155,0.12)',
      warn: '#FFC857',
      warnSoft: 'rgba(255,200,87,0.12)',
      bad: '#FF7A85',
      badSoft: 'rgba(255,122,133,0.12)',
      s1: '#7FD3FF',
      s2: '#FFB3D9',
      s3: '#C7F27A',
      s4: '#FFD29A',
      s5: '#B9A6FF',
      s6: '#7FF0D4',
    },
  },
  porcelain: {
    id: 'porcelain',
    name: 'Porcelain',
    scheme: 'light',
    wallBase: '#EEF1F6',
    wallPeak: '#D6E4FF',
    vars: {
      ...lightCommon,
      wall: 'radial-gradient(60% 55% at 10% 0%, #D6E4FF 0%, transparent 60%), radial-gradient(50% 50% at 90% 10%, #FFE1EC 0%, transparent 60%), radial-gradient(60% 55% at 50% 100%, #DDF3EC 0%, transparent 60%), #EEF1F6',
      glass: 'rgba(255,255,255,0.58)',
      glassSolid: 'rgba(250,251,253,0.98)',
      mat: 'rgba(255,255,255,0.82)',
      raised: '#FFFFFF',
      line: 'rgba(15,20,40,0.10)',
      line2: 'rgba(15,20,40,0.18)',
      text: '#0E1220',
      text2: '#3F4659',
      text3: '#596075',
      accent: '#2F5BEA',
      accentSoft: 'rgba(47,91,234,0.10)',
      onAccent: '#FFFFFF',
      ok: '#0D7F42',
      okSoft: 'rgba(13,127,66,0.10)',
      warn: '#8F5400',
      warnSoft: 'rgba(143,84,0,0.10)',
      bad: '#C42B2B',
      badSoft: 'rgba(196,43,43,0.09)',
      ctrl: 'rgba(15,20,40,0.05)',
      track: 'rgba(15,20,40,0.12)',
      s1: '#1F7FC9',
      s2: '#C2417E',
      s3: '#5E8A12',
      s4: '#B4650A',
      s5: '#6A4FD0',
      s6: '#0E8C7E',
    },
  },
  graphite: {
    id: 'graphite',
    name: 'Graphite',
    scheme: 'dark',
    wallBase: '#0B0B0D',
    wallPeak: '#1C1C22',
    vars: {
      ...darkCommon,
      wall: 'radial-gradient(80% 60% at 50% 0%, #1C1C22 0%, transparent 70%), #0B0B0D',
      glass: 'rgba(30,30,34,0.86)',
      glassSolid: 'rgba(30,30,34,0.99)',
      mat: 'rgba(22,22,26,0.96)',
      raised: 'rgba(38,38,44,0.98)',
      line: 'rgba(255,255,255,0.08)',
      text: '#F5F5F7',
      text2: '#BDBDC4',
      text3: '#94949C',
      accent: '#64D2FF',
      accentSoft: 'rgba(100,210,255,0.14)',
      onAccent: '#061820',
      ok: '#30D158',
      okSoft: 'rgba(48,209,88,0.12)',
      warn: '#FFD60A',
      warnSoft: 'rgba(255,214,10,0.10)',
      bad: '#FF6961',
      badSoft: 'rgba(255,105,97,0.12)',
      s1: '#BF8CFF',
      s2: '#FF8FAB',
      s3: '#9FD8FF',
      s4: '#FFC48C',
      s5: '#A8E6A1',
      s6: '#F5E07A',
    },
  },
  moss: {
    id: 'moss',
    name: 'Moss',
    scheme: 'dark',
    wallBase: '#0A120E',
    wallPeak: '#1E4A33',
    vars: {
      ...darkCommon,
      wall: 'radial-gradient(60% 55% at 15% 15%, #1E4A33 0%, transparent 60%), radial-gradient(50% 50% at 85% 85%, #3B4A1A 0%, transparent 60%), #0A120E',
      glass: 'rgba(16,26,20,0.58)',
      glassSolid: 'rgba(16,26,20,0.98)',
      mat: 'rgba(11,19,15,0.80)',
      raised: 'rgba(24,36,29,0.94)',
      text: '#EEF4EF',
      text2: '#B6C6BA',
      text3: '#8FA294',
      accent: '#E8C872',
      accentSoft: 'rgba(232,200,114,0.15)',
      onAccent: '#1B1606',
      ok: '#7BE0A5',
      okSoft: 'rgba(123,224,165,0.12)',
      warn: '#FFB86B',
      warnSoft: 'rgba(255,184,107,0.12)',
      bad: '#FF7B7B',
      badSoft: 'rgba(255,123,123,0.12)',
      s1: '#8FD3FF',
      s2: '#F7A8D8',
      s3: '#C6B9FF',
      s4: '#FFD29A',
      s5: '#9FE8E0',
      s6: '#E6F08A',
    },
  },
  ember: {
    id: 'ember',
    name: 'Ember',
    scheme: 'dark',
    wallBase: '#100907',
    wallPeak: '#6A2414',
    vars: {
      ...darkCommon,
      wall: 'radial-gradient(60% 55% at 10% 10%, #6A2414 0%, transparent 60%), radial-gradient(50% 50% at 90% 30%, #4A2C10 0%, transparent 60%), radial-gradient(60% 55% at 50% 100%, #2E1450 0%, transparent 60%), #100907',
      glass: 'rgba(30,18,14,0.58)',
      glassSolid: 'rgba(30,18,14,0.98)',
      mat: 'rgba(20,12,10,0.80)',
      raised: 'rgba(40,26,21,0.94)',
      text: '#FBF1EC',
      text2: '#D6C2B9',
      text3: '#AE978E',
      accent: '#FF9F80',
      accentSoft: 'rgba(255,159,128,0.15)',
      onAccent: '#220C05',
      ok: '#6EE7A8',
      okSoft: 'rgba(110,231,168,0.12)',
      warn: '#FFD166',
      warnSoft: 'rgba(255,209,102,0.12)',
      bad: '#FF6B81',
      badSoft: 'rgba(255,107,129,0.12)',
      s1: '#8EC9FF',
      s2: '#F2B8FF',
      s3: '#C4F08A',
      s4: '#FFE08A',
      s5: '#9FF0E0',
      s6: '#B8B4FF',
    },
  },
  sand: {
    id: 'sand',
    name: 'Sand',
    scheme: 'light',
    wallBase: '#F6F2EC',
    wallPeak: '#F2DEC4',
    vars: {
      ...lightCommon,
      wall: 'radial-gradient(60% 55% at 10% 10%, #F2DEC4 0%, transparent 60%), radial-gradient(50% 50% at 90% 20%, #E9E3F7 0%, transparent 60%), radial-gradient(60% 55% at 50% 100%, #DCEFE6 0%, transparent 60%), #F6F2EC',
      glass: 'rgba(255,252,247,0.62)',
      glassSolid: 'rgba(253,251,248,0.99)',
      mat: 'rgba(255,253,250,0.86)',
      raised: '#FFFFFF',
      line: 'rgba(40,30,20,0.11)',
      line2: 'rgba(40,30,20,0.19)',
      text: '#1C1712',
      text2: '#4C4339',
      text3: '#655B50',
      accent: '#5B47D6',
      accentSoft: 'rgba(91,71,214,0.10)',
      onAccent: '#FFFFFF',
      ok: '#0F7A46',
      okSoft: 'rgba(15,122,70,0.10)',
      warn: '#8C5200',
      warnSoft: 'rgba(140,82,0,0.10)',
      bad: '#BF2F2F',
      badSoft: 'rgba(191,47,47,0.09)',
      ctrl: 'rgba(40,30,20,0.05)',
      track: 'rgba(40,30,20,0.12)',
      s1: '#1F78B4',
      s2: '#B23A7A',
      s3: '#4D7F0E',
      s4: '#A8590C',
      s5: '#5B47D6',
      s6: '#0E8070',
    },
  },
};

export const THEME_IDS = Object.keys(THEMES) as ThemeId[];

/** The theme a choice stands for: 'auto' follows the system, Dusk when dark and Porcelain when light. */
export function resolveTheme(choice: ThemeChoice, systemDark: boolean): Theme {
  if (choice === 'auto') return systemDark ? THEMES.dusk : THEMES.porcelain;
  return THEMES[choice] ?? THEMES.dusk;
}

/** camelCase token name to its CSS variable: accentSoft -> --g-accent-soft. */
export function cssVar(name: string): string {
  return `--g-${name.replace(/[A-Z0-9]/g, (c) => `-${c.toLowerCase()}`)}`;
}

/** The colour of output number `i` (0-based) in the current theme, as a CSS value. */
export function seriesVar(i: number): string {
  return `var(--g-s-${(i % 6) + 1})`;
}
