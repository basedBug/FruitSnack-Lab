import { defineConfig } from 'vite';

import { mockApiPlugin } from './mock/mock-api';

export default defineConfig(({ mode }) => {
  const mock = mode === 'mock';

  return {
    root: '.',
    base: '/',
    publicDir: 'public',
    build: {
      outDir: '../data',
      emptyOutDir: true,
      target: 'es2020',
    },
    server: {
      host: true,
      port: 5173,
      ...(mock
        ? {}
        : {
            proxy: {
              '/api': {
                target: 'http://fruitsnack.local',
                changeOrigin: true,
              },
            },
          }),
    },
    plugins: mock ? [mockApiPlugin()] : [],
  };
});
