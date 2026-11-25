import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';

import { HuysyncProvider } from './api/HuysyncContext';
import { App } from './App';
import { ThemeProvider } from './ui/ThemeProvider';
import './fonts.css';
import './styles.css';
import './polish.css';

const root = document.getElementById('root');
if (root) {
  createRoot(root).render(
    <StrictMode>
      <ThemeProvider>
        <HuysyncProvider>
          <App />
        </HuysyncProvider>
      </ThemeProvider>
    </StrictMode>,
  );
}
