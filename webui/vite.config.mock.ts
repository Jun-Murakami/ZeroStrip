import { readFileSync } from 'fs'
import { mergeConfig, type Plugin } from 'vite'
import base from './vite.config'

// 画面だけをブラウザで確かめる開発サーバー（npm run dev:mock）。
//  プラグイン側の代わりをする mock/juceBackend.js を、ページのどのスクリプトよりも先に動かす。
const read = (path: string) => readFileSync(new URL(path, import.meta.url), 'utf-8')

const mockBackend: Plugin = {
  name: 'mock-juce-backend',
  apply: 'serve',
  transformIndexHtml: () => {
    const parameters = read('../tests/parameters.txt').split(/\r?\n/).filter((line) => line !== '')
    const setup = `window.__MOCK_PARAMETERS__ = ${JSON.stringify(parameters)};\n`
    return [{ tag: 'script', injectTo: 'head-prepend', children: setup + read('./mock/juceBackend.js') }]
  },
}

export default mergeConfig(base, { plugins: [mockBackend], server: { port: 5194, strictPort: true } })
