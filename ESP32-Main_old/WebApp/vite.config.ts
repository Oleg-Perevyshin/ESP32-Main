// vite.config.ts
import { defineConfig } from 'vite'
import type { UserConfig } from 'vite'
import { svelte } from '@sveltejs/vite-plugin-svelte'
import compression from 'vite-plugin-compression'
import tailwindcss from '@tailwindcss/vite'
// import { viteStaticCopy } from 'vite-plugin-static-copy'

const config: UserConfig = {
  plugins: [
    svelte(),
    tailwindcss(),
    compression({
      verbose: true,
      disable: false,
      threshold: 10240,
      algorithm: 'gzip',
      ext: '.gz',
      deleteOriginFile: true,
    }),
    // viteStaticCopy({
    //   targets: [
    //     {
    //       src: 'static/**/*', /* Копируем все файлы из папки static */
    //       dest: '', /* Копируем в корень outDir */
    //     },
    //   ],
    // }),
  ],
  root: 'src',
  build: {
    outDir: '../../components/http_server/web',
    emptyOutDir: true,
    rollupOptions: {
      output: {
        entryFileNames: '[name].js',
        assetFileNames: '[name].css',
      },
    },
  },
}

export default defineConfig(config)
