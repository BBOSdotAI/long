import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';
import { App } from './App.tsx';
import './style.css';

createRoot(document.getElementById('root')!).render(
  <StrictMode>
    <App />
  </StrictMode>,
);

// `long build --target test` and `long dev --self-test` build with this mode; release builds drop it.
if (import.meta.env.MODE === 'test') void import('./self-test.ts');
