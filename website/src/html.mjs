import { existsSync, readFileSync, statSync } from 'node:fs'
import { site } from './site.mjs'

export const escape = text => String(text).replaceAll('&', '&amp;').replaceAll('<', '&lt;').replaceAll('>', '&gt;').replaceAll('"', '&quot;')

const paths = {
  download: '<path d="M12 4v11m-4.5-4.5L12 15l4.5-4.5M5 19.5h14"/>',
  out: '<path d="M7 17 17 7m-8 0h8v8"/>',
  play: '<path d="M8 5.5v13l10.5-6.5z" fill="currentColor"/>',
  stop: '<rect x="7" y="7" width="10" height="10" rx="1" fill="currentColor"/>',
  sound: '<path d="M4 10v4h3.5L12 18V6L7.5 10zM15.5 9a4 4 0 0 1 0 6M18 6.5a8 8 0 0 1 0 11"/>',
  silent: '<path d="M4 10v4h3.5L12 18V6L7.5 10zM16 9.5l5 5m0-5-5 5"/>',
  next: '<path d="M5 12h14m-5.5-5.5L19 12l-5.5 5.5"/>',
  back: '<path d="M19 12H5m5.5-5.5L5 12l5.5 5.5"/>',
  search: '<circle cx="11" cy="11" r="6"/><path d="m15.5 15.5 4.5 4.5"/>'
}
export const icon = name => `<svg class="icon" viewBox="0 0 24 24" aria-hidden="true">${paths[name]}</svg>`
export const mark = '<svg class="icon" viewBox="0 0 24 24" aria-hidden="true"><path fill="currentColor" stroke="none" d="M12 1.8a10.4 10.4 0 0 0-3.3 20.3c.5.1.7-.2.7-.5v-1.9c-2.9.6-3.5-1.2-3.5-1.2-.5-1.2-1.2-1.5-1.2-1.5-.9-.7.1-.6.1-.6 1 .1 1.6 1.1 1.6 1.1.9 1.6 2.4 1.1 3 .9.1-.7.4-1.1.7-1.4-2.3-.3-4.7-1.2-4.7-5.2 0-1.1.4-2 1.1-2.8-.1-.3-.5-1.3.1-2.8 0 0 .9-.3 2.9 1.1a10 10 0 0 1 5.2 0c2-1.4 2.9-1.1 2.9-1.1.6 1.5.2 2.5.1 2.8.7.8 1.1 1.7 1.1 2.8 0 4-2.4 4.9-4.7 5.2.4.3.7 1 .7 1.9v2.9c0 .3.2.6.7.5A10.4 10.4 0 0 0 12 1.8"/></svg>'

function sizeOf(file) {
  const b = readFileSync(file)
  const kind = b.toString('latin1', 12, 16)
  if (kind === 'VP8X') return [1 + b.readUIntLE(24, 3), 1 + b.readUIntLE(27, 3)]
  if (kind === 'VP8L') {
    const bits = b.readUInt32LE(21)
    return [1 + (bits & 0x3fff), 1 + ((bits >> 14) & 0x3fff)]
  }
  return [b.readUInt16LE(26) & 0x3fff, b.readUInt16LE(28) & 0x3fff]
}

export function shot(name, alt, { sizes = '(min-width: 1000px) 70vw, 94vw', first = false, name: label = '' } = {}) {
  const file = part => new URL(`../../docs/screenshots/${name}${part}.webp`, import.meta.url)
  const [w, h] = sizeOf(file(''))
  const small = existsSync(file('-small')) ? `srcset="~/assets/shots/${name}-small.webp ${w / 2}w, ~/assets/shots/${name}.webp ${w}w" sizes="${sizes}" ` : ''
  return `<img ${label ? `class="${label}" ` : ''}src="~/assets/shots/${name}.webp" ${small}width="${w / 2}" height="${h / 2}" alt="${escape(alt)}"${first ? ' fetchpriority="high"' : ' loading="lazy"'} decoding="async">`
}

export const cap = key => `<kbd>${escape(key)}</kbd>`
export const caps = keys => keys.split('+').map(cap).join('<span class="plus">+</span>')

export function sheet(text) {
  let out = '', group = ''
  for (const c of text) {
    if (c === '[' || c === '{') group = c
    const kind = c === '[' || c === ']' ? 'cb' : c === '{' || c === '}' ? 'rb' : c === '-' ? 'da' : c === '|' ? 'ba' : /\s/.test(c) ? '' : group === '[' ? 'cn' : group === '{' ? 'rn' : ''
    if (c === ']' || c === '}') group = ''
    out += kind ? `<i class="${kind}">${escape(c)}</i>` : escape(c)
  }
  return out
}

export function source(list) {
  let folder = ''
  const links = list.split(', ').map(name => {
    const file = name.includes('/') ? name : `${folder}/${name}`
    folder = file.slice(0, file.lastIndexOf('/'))
    const kind = statSync(new URL(`../../${file}`, import.meta.url)).isDirectory() ? 'tree' : 'blob'
    return `<a href="${site.repo}/${kind}/main/${file}">${name}</a>`
  })
  return `<p class="file">${links.join(', ')}</p>`
}
