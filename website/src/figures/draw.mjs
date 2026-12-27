import { escape } from '../html.mjs'

let serial = 0
export const text = (x, y, value, { size = 15, fill = '#fafafa', anchor = 'start', weight = 400, mono = false } = {}) =>
  `<text x="${x}" y="${y}" fill="${fill}" font-size="${size}" font-weight="${weight}" text-anchor="${anchor}"${mono ? ' class="mono"' : ''}>${escape(value)}</text>`
export const line = (x1, y1, x2, y2, stroke = '#2f2f2f', width = 1, more = '') => `<line x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}" stroke="${stroke}" stroke-width="${width}" ${more}/>`
export const bar = (x, y, w, h, fill, r = 2, more = '') => `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="${r}" fill="${fill}" ${more}/>`
export const box = (x, y, w, h, title, sub = '', { bright = false } = {}) => {
  const lines = sub ? sub.split('\n') : [], top = y + h / 2 - lines.length * 9 + 5
  return `<rect x="${x + 0.5}" y="${y + 0.5}" width="${w}" height="${h}" rx="6" fill="${bright ? '#f4f4f4' : '#0f0f0f'}" stroke="${bright ? '#f4f4f4' : '#444'}"/>${text(x + w / 2, top, title, { anchor: 'middle', weight: 600, fill: bright ? '#000' : '#fafafa' })}${lines.map((l, i) => text(x + w / 2, top + 19 + i * 17, l, { anchor: 'middle', size: 13, fill: bright ? '#444' : '#a8a8a8' })).join('')}`
}
export const arrow = (points, label = '', { x, y, anchor = 'middle', dim = false } = {}) => {
  const [ax, ay] = points.at(-2), [bx, by] = points.at(-1), turn = Math.atan2(by - ay, bx - ax), c = dim ? '#5c5c5c' : '#b0b0b0'
  const tip = [[-9, -4.5], [-9, 4.5]].map(([dx, dy]) => `${(bx + dx * Math.cos(turn) - dy * Math.sin(turn)).toFixed(1)},${(by + dx * Math.sin(turn) + dy * Math.cos(turn)).toFixed(1)}`)
  const end = [bx - 8 * Math.cos(turn), by - 8 * Math.sin(turn)]
  return `<polyline points="${[...points.slice(0, -1), end].map(p => p.join(',')).join(' ')}" fill="none" stroke="${c}" stroke-width="1.5" stroke-linejoin="round"/><polygon points="${bx},${by} ${tip.join(' ')}" fill="${c}"/>${label ? text(x ?? (ax + bx) / 2, y ?? Math.min(ay, by) - 9, label, { anchor, size: 13, fill: '#a8a8a8' }) : ''}`
}
export const drawing = (w, h, title, body, caption = '', kind = '') => {
  const id = `f${++serial}`
  return `<figure class="drawing ${kind}"><div class="scroll" tabindex="0" role="group" aria-label="${escape(title)}"><svg viewBox="0 0 ${w} ${h}" role="img" aria-labelledby="${id}"><title id="${id}">${escape(title)}</title>${body}</svg></div>${caption ? `<figcaption>${caption}</figcaption>` : ''}</figure>`
}
