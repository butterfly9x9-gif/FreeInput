import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';
import tailwindcss from '@tailwindcss/vite';
import path from 'node:path';
import localizeDisplay from './localize-display.mjs';
export default defineConfig({plugins:[react({babel:{plugins:[localizeDisplay]}}),tailwindcss()],base:'./',resolve:{alias:{'@':path.resolve(import.meta.dirname,'src')}},build:{target:'es2022',sourcemap:false}});
