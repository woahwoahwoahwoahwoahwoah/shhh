import { readFileSync } from 'node:fs'
import { sheet } from '../html.mjs'
import { arrow, bar, box, drawing, line, text } from './draw.mjs'

const data = JSON.parse(readFileSync(new URL('./passacaglia.json', import.meta.url), 'utf8'))
const layer = (title, words, drawn, tall) => `<div class="layer"><div class="told"><h2>${title}</h2><p>${words}</p></div><div class="draw" style="height:${tall}rem">${drawn}</div></div>`
const guides = data.beats.filter(b => b[1]).map(b => `<i class="guide strong" style="left:${b[0] / 10}%"></i>`).join('')
const range = data.high - data.low + 1
const wave = `${guides}<svg class="wave" viewBox="0 0 1000 100" preserveAspectRatio="none" aria-hidden="true"><path d="${data.wave}"/></svg>`
const heat = `${guides}<img class="heat" src="~/assets/heard.png" width="517" height="52" alt="">`
const found = guides + data.notes.map(([m, x, w]) => `<i class="bar" style="left:${x / 10}%;width:${Math.max(0.3, w / 10)}%;top:${((data.high - m) / range * 100).toFixed(1)}%"></i>`).join('')
const beat = data.beats.map(([x, n]) => `<i class="guide ${n ? 'strong' : ''}" style="left:${x / 10}%"></i>${n ? `<span class="at when" style="left:${x / 10}%">Bar ${n}</span>` : ''}`).join('')
const rows = []
const written = guides + data.events.map(([t, x]) => {
  const wide = t.length * 0.92 + 0.5, px = x / 10
  let r = rows.findIndex(end => px >= end)
  if (r < 0) r = rows.push(0) - 1
  rows[r] = px + wide
  return `<span class="at token" style="left:${px}%;top:${r * 1.35 + 0.35}rem">${sheet(t)}</span>`
}).join('')

export const soundLayers = `<figure class="strata" aria-label="Six seconds of a recording in five stages, from the waveform to the sheet">
${layer('The sound', 'Decoded piece by piece and mixed to one channel, so a long recording never has to fit into memory.', wave, 6)}
${layer('What was heard', 'For every 11.6 milliseconds and every one of 88 keys: how strongly does it sound?', heat, 11)}
${layer('Notes', 'A note begins where a start is heard and lasts as long as its key keeps sounding.', found, 11)}
${layer('The beat', 'Found from the notes themselves, at 123 beats per minute. Bars become the lines of the sheet.', beat, 2.4)}
${layer('The sheet', 'Every note keeps its own time, so it plays back as it was played.', written, rows.length * 1.35 + 0.9)}
<figcaption>Six seconds of Handel's Passacaglia as shhh read them. All five rows are its own data.</figcaption>
</figure>`

export const live = (() => {
  const x = s => 170 + s * 150, w = 1080, lanes = [['Sound', 'highest priority'], ['Notes', 'normal priority'], ['Check', 'lowest priority']]
  let body = lanes.map(([a, b], i) => text(0, 42 + i * 84, a, { weight: 600 }) + text(0, 61 + i * 84, b, { size: 13, fill: '#8a8a8a' }) + line(170, 48 + i * 84, w, 48 + i * 84, '#2b2b2b')).join('')
  for (let s = 0; s < 4; s += 0.045) body += bar(x(s), 37, 3.4, 11 + (Math.sin(s * 9) + 1) * 6, '#7d7d7d', 1)
  for (let s = 0.4; s <= 4.4; s += 0.4) body += arrow([[x(s), 60], [x(s), 116]], '', { dim: true }) + bar(x(s) - 4, 120, 26, 24, '#f4f4f4', 3)
  body += text(x(0.4) - 4, 163, 'every 0.4 s', { size: 13, fill: '#a8a8a8' }) + line(x(4), 14, x(4), 232, '#666', 1, 'stroke-dasharray="3 4"') + text(x(4) + 8, 24, 'Stop', { size: 13, fill: '#a8a8a8' })
  for (const s of [1.3, 2.7]) body += bar(x(s), 203, 105, 26, '#3fb774', 3)
  body += bar(x(4.1), 203, 160, 26, '#3fb774', 3) + text(x(4.1) + 80, 221, 'Shhh Audio Engine', { anchor: 'middle', size: 13, fill: '#000', weight: 600 })
  return drawing(w, 246, 'Three lanes. Sound is captured without a break, notes are read from it every 0.4 seconds, and the Shhh Audio Engine goes over them in larger steps, the last of them after Stop.', body, 'On a processor without AVX2, the check runs only after Stop.')
})()

export const attacks = (() => {
  const w = 1080, x = i => 40 + i * 3.3, y = db => 20 - db * 5.2, shown = [['piano_single', 'Piano', '#f4f4f4', 3], ['violin', 'Violin', '#8ca9d4', 1.6], ['voice', 'Voice', '#86b83e', 1.6], ['church_organ', 'Organ', '#ae8bf5', 1.6]]
  let body = [0, -10, -20, -30].map(db => line(40, y(db), 445, y(db), '#262626') + text(34, y(db) + 4, String(db).replace('-', '−'), { size: 12, fill: '#8a8a8a', anchor: 'end' })).join('')
  for (const [key, , color, width] of [...shown].reverse()) body += `<polyline fill="none" stroke="${color}" stroke-width="${width}" stroke-linejoin="round" points="${data.curves[key].map((v, i) => `${x(i).toFixed(1)},${y(Math.max(-31, v)).toFixed(1)}`).join(' ')}"/>`
  body += text(40, 206, 'the start', { size: 13, fill: '#a8a8a8' }) + text(445, 206, '0.55 s', { size: 13, fill: '#a8a8a8', anchor: 'end' }) + text(40, 228, 'Loudness in decibels', { size: 13, fill: '#8a8a8a' })
  body += shown.map(([, label, color, width], i) => line(500, 42 + i * 40, 530, 42 + i * 40, color, width) + text(544, 47 + i * 40, label, { weight: i ? 400 : 600 })).join('')
  body += text(660, 47, 'starts at once and fades by itself', { fill: '#a8a8a8' }) + text(660, 87, 'swells under the bow, then stops', { fill: '#a8a8a8' }) + text(660, 127, 'stays level and wanders in pitch', { fill: '#a8a8a8' }) + text(660, 167, 'holds for as long as the key is down', { fill: '#a8a8a8' })
  return drawing(w, 240, 'Loudness of four notes over half a second. The piano note falls by more than ten decibels, the others hold their level.', body, 'One note each, played by Windows\' own instruments. shhh measures the start, the fade and the steadiness of pitch.')
})()

export const video = drawing(1080, 200, 'Picture and sound of a video are read separately and combined into one list of notes.', box(0, 60, 150, 74, 'Video', 'picture and sound')
  + box(290, 0, 210, 74, 'Keys', 'found, then followed\nfrom lit to dark') + box(290, 124, 210, 74, 'Sound', 'read by the\nShhh Audio Engine')
  + arrow([[150, 84], [220, 84], [220, 37], [290, 37]]) + arrow([[150, 110], [220, 110], [220, 161], [290, 161]])
  + box(660, 60, 180, 74, 'Lined up', 'shifted until both agree', { bright: true }) + arrow([[500, 37], [580, 37], [580, 84], [660, 84]], 'which key, which hand', { x: 512, y: 24, anchor: 'start' }) + arrow([[500, 161], [580, 161], [580, 110], [660, 110]], 'when, how hard', { x: 512, y: 184, anchor: 'start' })
  + box(950, 60, 128, 74, 'Notes', 'to check') + arrow([[840, 97], [950, 97]]))
