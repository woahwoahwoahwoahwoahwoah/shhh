import { createHash } from 'node:crypto'
import { cp, mkdir, readFile, readdir, rm, writeFile } from 'node:fs/promises'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { guidePages } from './src/guide.mjs'
import { layout } from './src/layout.mjs'
import { site } from './src/site.mjs'

const root = path.dirname(fileURLToPath(import.meta.url))
const project = path.dirname(root)
const from = (...parts) => path.join(root, 'src', ...parts)
const to = (...parts) => path.join(root, 'dist', ...parts)

const join = async (folder, names) => (await Promise.all(names.map(name => readFile(from(folder, name), 'utf8')))).join('\n')
const smaller = css => css.replace(/\s*\n\s*/g, '').replace(/\s*([{};,>])\s*/g, '$1').replace(/:\s+/g, ':').replace(/;}/g, '}')
const stamp = text => createHash('sha256').update(text).digest('hex').slice(0, 10)

await rm(to(), { recursive: true, force: true })
await mkdir(to('assets'), { recursive: true })

const css = smaller(await join('styles', ['base.css', 'frame.css', 'player.css', 'home.css', 'features.css', 'technology.css', 'reading.css', 'download.css']))
const js = `(() => {\n'use strict'\n${await join('scripts', ['frame.js', 'waltz.js', 'player.js', 'docs.js', 'release.js'])}\n})()\n`
await writeFile(to('assets', 'site.css'), css)
await writeFile(to('assets', 'site.js'), js)
await cp(from('fonts'), to('assets', 'fonts'), { recursive: true })
await cp(from('images'), to('assets'), { recursive: true })
await cp(from('root'), to(), { recursive: true })
await mkdir(to('assets', 'shots'))
for (const name of await readdir(path.join(project, 'docs', 'screenshots')))
  if (name.endsWith('.webp')) await cp(path.join(project, 'docs', 'screenshots', name), to('assets', 'shots', name))

const pages = []
for (const name of ['home', 'features', 'playback', 'transcription', 'problems', 'download', 'missing'])
  pages.push(...[(await import(`./src/pages/${name}.mjs`)).page].flat())
const guide = await guidePages(path.join(project, 'docs', 'guide'))
pages.push(...guide.pages)
await mkdir(to('docs'), { recursive: true })
await writeFile(to('docs', 'find.json'), JSON.stringify(guide.words))

const tags = { css: stamp(css), js: stamp(js) }
for (const page of pages) {
  const base = page.path === '404.html' ? site.base : '../'.repeat(page.path.split('/').length - 1) || './'
  const html = (await layout(page, tags)).replaceAll('~/', base)
  const file = page.path.endsWith('.html') ? to(page.path) : to(page.path, 'index.html')
  await mkdir(path.dirname(file), { recursive: true })
  await writeFile(file, html)
}

const listed = pages.filter(page => page.path !== '404.html').map(page => `<url><loc>${site.address}${page.path}</loc></url>`)
await writeFile(to('sitemap.xml'), `<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">${listed.join('')}</urlset>\n`)
await writeFile(to('robots.txt'), `User-agent: *\nAllow: /\nSitemap: ${site.address}sitemap.xml\n`)
await writeFile(to('.nojekyll'), '')
console.log(`${pages.length} pages for shhh ${site.version} in ${path.relative(process.cwd(), to())}`)
