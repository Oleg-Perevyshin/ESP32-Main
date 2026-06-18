// vite.config.ts
import { defineConfig } from 'vite'
import type { UserConfig } from 'vite'
import { svelte } from '@sveltejs/vite-plugin-svelte'
import compression from 'vite-plugin-compression'
import tailwindcss from '@tailwindcss/vite'
import { visualizer } from 'rollup-plugin-visualizer'

const config: UserConfig = {
  plugins: [
    svelte(),
    tailwindcss(),
    visualizer({ open: true, filename: 'stats.html' }),
    compression({
      verbose: true,
      disable: false,
      threshold: 10240,
      algorithm: 'gzip',
      ext: '.gz',
      deleteOriginFile: true,
    }),
  ],
  root: 'src',
  build: {
    outDir: '../../components/core/http_service/web',
    emptyOutDir: false,
    rollupOptions: {
      output: {
        entryFileNames: '[name].js',
        assetFileNames: '[name].css',
      },
    },
  },
}

export default defineConfig(config)
