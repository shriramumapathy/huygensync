import { Theme } from '@astryxdesign/core/theme';
import { neutralTheme } from '@astryxdesign/theme-neutral/built';
import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';

import { HuysyncProvider } from './api/HuysyncContext';
import { App } from './App';
import './styles.css';

const root = document.getElementById('root');
if (root) {
  createRoot(root).render(
    <StrictMode>
      <Theme theme={neutralTheme} mode="dark">
        <HuysyncProvider>
          <App />
        </HuysyncProvider>
      </Theme>
    </StrictMode>,
  );
}
