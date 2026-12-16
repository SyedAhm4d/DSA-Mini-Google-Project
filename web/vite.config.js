import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';
import tailwindcss from '@tailwindcss/vite';

// 127.0.0.1, not localhost: Node on Windows may resolve localhost to IPv6 (::1),
// but the C++ server listens on IPv4 only.
export default defineConfig({
  plugins: [react(), tailwindcss()],
  server: {
    proxy: {
      '/search': 'http://127.0.0.1:18080',
      '/autocomplete': 'http://127.0.0.1:18080',
      '/doc': 'http://127.0.0.1:18080',
      '/popular': 'http://127.0.0.1:18080',
      '/ingest': 'http://127.0.0.1:18080',
    },
  },
});
