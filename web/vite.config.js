import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';
import tailwindcss from '@tailwindcss/vite';

export default defineConfig({
  plugins: [react(), tailwindcss()],
  server: {
    proxy: {
      '/search': 'http://localhost:18080',
      '/autocomplete': 'http://localhost:18080',
      '/ingest': 'http://localhost:18080',
    },
  },
});
