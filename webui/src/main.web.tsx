// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';
import App from './App.tsx';
import { WebDemoFrame } from './components/WebDemoFrame.tsx';

// Web デモの入口（index.web.html）。プラグインの入口は main.tsx。
//  分けてあるのは、再生バーやメニューなど Web だけのものを、プラグインに入れないため。
createRoot(document.getElementById('root')!).render(
  <StrictMode>
    <WebDemoFrame>
      <App />
    </WebDemoFrame>
  </StrictMode>,
);
