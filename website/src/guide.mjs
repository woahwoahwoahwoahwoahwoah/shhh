import { readFile } from 'node:fs/promises'
import path from 'node:path'
import { escape, icon, shot } from './html.mjs'
import { render } from './markdown.mjs'
import { site } from './site.mjs'

export const chapters = [
  ['Start', [
    ['getting-started', 'From the download to your first song'],
    ['installation', 'What you need, where to get it, and the first start'],
    ['main-interface', 'Sidebar, top bar, Autoplayer, layouts and the tray'],
    ['updates', 'How new versions arrive, and how they are checked']
  ]],
  ['Play', [
    ['playback', 'Automatic, Manual and Natural, speed, loops and targets'],
    ['playback-engines', 'How a sheet becomes notes in time'],
    ['note-configuration', 'Delays, spreads, rules, curves and small mistakes'],
    ['smart-humanization', 'Pedal, loudness and small timing changes, like a person'],
    ['midi', 'Keyboards, outputs, the bridge, velocity and tracks'],
    ['keyboard-shortcuts', 'Every key and how to change it']
  ]],
  ['Sheets', [
    ['sheet-library', 'Community sheets and MuseScore scores'],
    ['sheets-and-editor', 'Your own library, and three ways to edit'],
    ['notation', 'How sheets are written']
  ]],
  ['Transcribe', [
    ['transcription', 'MIDI, scores, PDFs and videos'],
    ['audio-reader', 'Recordings into notes'],
    ['listening-floater', 'What your PC plays, written down live']
  ]],
  ['Look and windows', [
    ['visual-viewer', 'Notes on a timeline, and the Piano Visualizer'],
    ['floaters', 'Eleven small windows over your game'],
    ['compact-mode', 'A small window with the player, the library and settings'],
    ['themes', 'Built-in themes, your own, and glass']
  ]],
  ['Reference', [
    ['settings', 'What each setting does, and its default'],
    ['files-and-extensions', 'Where your data is, and how to extend shhh'],
    ['troubleshooting', 'When something doesn\'t work'],
    ['faq', 'Short answers to common questions']
  ]]
]

const link = to => {
  if (to.startsWith(site.address)) return `~/${to.slice(site.address.length)}`
  const page = /^([\w-]+)\.md(#.*)?$/.exec(to)
  return page ? `~/docs/${page[1]}/${page[2] || ''}` : to
}

const picture = (name, alt) => `<figure class="${/^(compact|floater|listening)/.test(name) ? 'loose' : 'framed'}"><a href="~/assets/shots/${name}.webp">${shot(name, alt, { sizes: '(min-width: 1240px) 44vw, (min-width: 860px) 70vw, 94vw' })}</a></figure>`

const plain = html => html.replace(/<[^>]*>/g, ' ').replace(/&\w+;/g, ' ').replace(/\s+/g, ' ').trim()

export async function guidePages(folder) {
  const all = []
  for (const [chapter, entries] of chapters)
    for (const [name, text] of entries) {
      const source = await readFile(path.join(folder, `${name}.md`), 'utf8')
      all.push({ name, chapter, text, ...render(source, { link, picture, notation: name === 'notation', keys: name !== 'notation' }) })
    }
  const side = now => `<nav class="side" aria-label="Documentation"><label class="find">${icon('search')}<span class="hidden">Search the documentation</span><input type="search" placeholder="Search" autocomplete="off" data-find="~/docs/find.json"></label><ul class="hits" hidden></ul><div class="tree"><a href="~/docs/"${now ? '' : ' aria-current="page"'}>Overview</a>${chapters.map(([chapter, entries]) => `<h2>${chapter}</h2>${entries.map(([name]) => `<a href="~/docs/${name}/"${name === now ? ' aria-current="page"' : ''}>${escape(all.find(p => p.name === name).title)}</a>`).join('')}`).join('')}</div></nav>`
  const pages = all.map((entry, i) => {
    const before = all[i - 1], after = all[i + 1]
    const toc = entry.headings.filter(h => h.level === 2)
    const lead = /<p>(.*?)<\/p>/s.exec(entry.html)
    return {
      path: `docs/${entry.name}/`,
      kind: 'reading',
      title: entry.title,
      description: plain(lead ? lead[1] : entry.text).slice(0, 155),
      body: `<div class="page book">${side(entry.name)}
<article class="text"><p class="where"><a href="~/docs/">Docs</a> <span>/</span> ${entry.chapter}</p><h1>${escape(entry.title)}</h1>
${entry.html}
<nav class="turn" aria-label="Next pages">${before ? `<a href="~/docs/${before.name}/">${icon('back')}<span><small>Before</small>${escape(before.title)}</span></a>` : '<span></span>'}${after ? `<a href="~/docs/${after.name}/"><span><small>Next</small>${escape(after.title)}</span>${icon('next')}</a>` : ''}</nav>
<p class="note"><a href="${site.repo}/blob/main/docs/guide/${entry.name}.md">Suggest a change to this page on GitHub</a></p>
</article>
<aside class="toc" aria-label="On this page"><h2>On this page</h2>${toc.map(h => `<a href="#${h.id}">${escape(h.text.replace(/[`*]/g, ''))}</a>`).join('')}</aside></div>`
    }
  })
  const index = {
    path: 'docs/',
    kind: 'reading',
    title: 'Documentation',
    description: 'How to install and use shhh: playback, MIDI, the Sheet Library, transcription, themes, shortcuts, settings and troubleshooting.',
    body: `<div class="page book">${side('')}
<article class="text shelf"><h1>Documentation</h1><p>How to use shhh, one topic per page. New here? <a href="~/docs/getting-started/">Getting started</a> takes you from the download to your first song.</p>
${chapters.map(([chapter, entries]) => `<section><h2>${chapter}</h2><dl>${entries.map(([name, text]) => `<div><dt><a href="~/docs/${name}/">${escape(all.find(p => p.name === name).title)}</a></dt><dd>${escape(text)}</dd></div>`).join('')}</dl></section>`).join('')}
</article></div>`
  }
  const words = all.flatMap(entry => {
    const parts = entry.html.split(/(?=<h[23] id=")/)
    return parts.map(part => {
      const head = /^<h[23] id="([^"]+)">.*?>(.*?)<\/a><\/h/.exec(part)
      return [entry.title, head ? plain(head[2]) : '', `${entry.name}/${head ? `#${head[1]}` : ''}`, plain(part.replace(/^<h[23].*?<\/h[23]>/, ''))]
    })
  })
  return { pages: [index, ...pages], words }
}
