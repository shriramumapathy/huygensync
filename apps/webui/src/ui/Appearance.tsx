// The appearance settings in the sidebar: the theme (or Auto, which follows the system's light or dark),
// how much glass, and how dense the tables are.
import { useAppearance, type Glass } from './ThemeProvider';
import { SegmentedControl, SegmentedControlItem, Switch } from './kit';
import { THEME_IDS, THEMES } from './themes';

export function Appearance() {
  const { choice, theme, glass, density, setChoice, setGlass, setDensity } = useAppearance();
  return (
    <div className="g-panel-inset" data-testid="appearance">
      <div className="g-row-between">
        <span style={{ fontSize: 12.5, fontWeight: 600 }}>Appearance</span>
        <span className="g-label">{choice === 'auto' ? `Auto · ${theme.name}` : theme.name}</span>
      </div>
      <div className="g-swatches">
        <button
          type="button"
          className="g-swatch"
          aria-label="Theme: auto, follows the system"
          aria-pressed={choice === 'auto'}
          title="Auto: Dusk when the system is dark, Porcelain when light"
          style={{ background: 'linear-gradient(135deg, #3A2A78 0 50%, #EEF1F6 50% 100%)' }}
          onClick={() => setChoice('auto')}
          data-testid="theme-auto"
        />
        {THEME_IDS.map((id) => (
          <button
            key={id}
            type="button"
            className="g-swatch"
            aria-label={`Theme: ${THEMES[id].name}`}
            aria-pressed={choice === id}
            title={THEMES[id].name}
            style={{ background: THEMES[id].vars.wall }}
            onClick={() => setChoice(id)}
            data-testid={`theme-${id}`}
          />
        ))}
      </div>
      <SegmentedControl label="Glass" size="sm" value={glass} onChange={(g) => setGlass(g as Glass)}>
        <SegmentedControlItem value="full" label="Full" />
        <SegmentedControlItem value="reduced" label="Reduced" />
        <SegmentedControlItem value="off" label="Off" />
      </SegmentedControl>
      <Switch label="Compact tables" value={density === 'compact'} onChange={(v) => setDensity(v ? 'compact' : 'comfortable')} />
    </div>
  );
}
