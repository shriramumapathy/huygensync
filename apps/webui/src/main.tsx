import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';

import { HuysyncProvider } from './api/HuysyncContext';
import { App } from './App';
import { ManualPage } from './manual/ManualPage';
import { Player } from './views/watch/Player';
import { ThemeProvider } from './ui/ThemeProvider';
import './fonts.css';
import './styles.css';
import './polish.css';

const root = document.getElementById('root');
if (root) {
  createRoot(root).render(
    <StrictMode>
      <ThemeProvider>
        {/* /manual: the manual alone, without a daemon connection. */}
        {/\/manual\/?$/.test(location.pathname) ? (
          <ManualPage />
        ) : /\/watch\/?$/.test(location.pathname) ? (
          // /watch: HuygenSync's own video player, opened by the Watch page on a screen of this computer.
          <HuysyncProvider>
            <Player />
          </HuysyncProvider>
        ) : (
          <HuysyncProvider>
            <App />
          </HuysyncProvider>
        )}
      </ThemeProvider>
    </StrictMode>,
  );
}
