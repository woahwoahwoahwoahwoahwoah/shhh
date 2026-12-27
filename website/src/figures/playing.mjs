import { sheet } from '../html.mjs'
import { arrow, bar, box, drawing, line, text } from './draw.mjs'

const layout = '1!2@34$5%6^78*9(0qQwWeErtTyYuiIoOpPasSdDfgGhHjJklLzZxcCvVbBnm'
const names = ['C', 'C♯', 'D', 'D♯', 'E', 'F', 'F♯', 'G', 'G♯', 'A', 'A♯', 'B']
const number = c => 36 + layout.indexOf(c)
const name = c => names[number(c) % 12] + (Math.floor(number(c) / 12) - 1)
const notes = [['u', 0, [500]], ['[6p]', 500, [500, 250]], ['a', 750, [250]], ['[etus]', 1000, [500, 500, 500, 500]], ['[etus]', 1500, [500, 500, 500, 500]], ['[2d]', 2000, [500, 250]], ['f', 2250, [250]], ['[eyig]', 2500, [500, 500, 500, 1000]], ['[eyi]', 3000, [500, 500, 500]]]
const span = 3600, at = ms => (ms / span * 100).toFixed(2)
const keys = token => [...token].filter(c => layout.includes(c))
const place = (ms, html, more = '') => `<span class="at ${more}" style="left:${at(ms)}%">${html}</span>`

const layer = (title, words, drawn, tall) => `<div class="layer"><div class="told"><h2>${title}</h2><p>${words}</p></div><div class="draw" style="height:${tall}rem">${drawn}</div></div>`
const guides = notes.map(([, ms]) => `<i class="guide" style="left:${at(ms)}%"></i>`).join('')

const written = () => {
  const total = notes.length, spot = i => 2 + i * 92 / total
  return `<div class="evenly">${notes.map(([t], i) => `<span style="left:${spot(i)}%">${sheet(t)}</span>`).join('')}</div><svg class="fan" viewBox="0 0 100 40" preserveAspectRatio="none" aria-hidden="true">${notes.map(([, ms], i) => `<path d="M${spot(i) + 0.9} 0C${spot(i) + 0.9} 22 ${at(ms)} 18 ${at(ms)} 40" vector-effect="non-scaling-stroke"/>`).join('')}</svg>`
}
const named = () => guides + notes.map(([t, ms]) => place(ms, keys(t).map(c => `<b>${name(c)}</b>`).reverse().join(''), 'names')).join('')
const planned = () => {
  const all = notes.flatMap(([t]) => keys(t).map(number)), low = Math.min(...all) - 3, high = Math.max(...all) + 1
  return guides + notes.flatMap(([t, ms, long]) => keys(t).map((c, i) => `<i class="bar ${keys(t).length > 1 ? 'chord' : ''}" style="left:${at(ms)}%;width:calc(${at(long[i])}% - 3px);top:${((high - number(c)) / (high - low) * 100).toFixed(1)}%"></i>`)).join('')
}
const due = () => guides + notes.map(([, ms]) => place(ms, (ms * 1000).toLocaleString('en-US').replaceAll(',', ' '), 'when')).join('')
const pressed = () => {
  const ups = new Map()
  for (const [t, ms, long] of notes) keys(t).forEach((c, i) => { const end = ms + long[i]; ups.set(end, (ups.get(end) || '') + c) })
  return guides + '<b class="row up">up</b><b class="row down">down</b>' + [...ups].filter(([ms]) => ms < span).map(([ms, c]) => place(ms, c, 'keys up')).join('') + notes.map(([t, ms]) => place(ms, keys(t).join(''), 'keys down')).join('')
}

export const sheetLayers = `<figure class="strata" aria-label="Nine notes of a waltz in five stages, from the text of the sheet to the key presses">
${layer('The text', 'What you see in the editor. It says which notes follow each other, and nothing about time.', written(), 6.4)}
${layer('Notes', 'Each character is a key of the 61, and each key is a pitch. Brackets make chords.', named(), 6.2)}
${layer('The plan', 'Every note gets a start, and every key of a chord its own length. Here they come from the score.', planned(), 8.5)}
${layer('Due times', 'Microseconds after the first note. Each is counted from when the last one was due, so delays don\'t add up.', due(), 2.6)}
${layer('Key presses', 'What the game receives. A key that plays again is let go first and then struck.', pressed(), 4.4)}
<figcaption>The first nine notes of Chopin's Waltz in A minor, as shhh imports them from a score.</figcaption>
</figure>`

export const threads = (() => {
  const x = ms => 150 + ms * 0.44, beats = [0, 250, 500, 750, 1000, 1250, 1500, 1750, 2000], w = 1080
  const lanes = [['The window', 'draws, reacts, lists'], ['Playback thread', 'one timer, one queue'], ['Your game', 'gets the keys']]
  let body = lanes.map(([a, b], i) => text(0, 46 + i * 92, a, { weight: 600 }) + text(0, 66 + i * 92, b, { size: 13, fill: '#8a8a8a' }) + line(150, 50 + i * 92, w, 50 + i * 92, '#2b2b2b')).join('')
  for (let ms = 10; ms < 2080; ms += 48) if (ms < 590 || ms > 1010) body += bar(x(ms), 39, 5 + (ms * 7) % 9, 22, '#565656')
  body += bar(x(610), 32, 400 * 0.44, 36, '#565656', 3) + text(x(810), 55, 'busy for 400 ms', { anchor: 'middle', size: 13, fill: '#fff' })
  body += arrow([[x(-40), 61], [x(-40), 130]], 'the plan', { x: x(-40) + 8, y: 102, anchor: 'start' })
  for (const ms of beats) body += line(x(ms), 126, x(ms), 158, '#fff', 3) + line(x(ms), 160, x(ms), 216, '#3a3a3a', 1, 'stroke-dasharray="3 4"') + bar(x(ms), 222, ms % 500 ? 60 : 96, 22, ms % 500 ? '#f4f4f4' : '#3fb774', 3)
  return drawing(w, 262, 'Three lanes over two seconds. The window is busy for 400 milliseconds, while the playback thread keeps striking a note every 250 milliseconds and the game receives them all on time.', body, 'Two seconds of playing. The window hangs in the middle, for example because a long list is being drawn. The notes don\'t notice.')
})()

export const drift = (() => {
  const gap = 88, start = 190, late = [0, 9, 5, 11, 4, 8, 12, 6, 9, 7], w = 1080
  const grid = late.map((_, i) => line(start + i * gap, 20, start + i * gap, 176, '#333')).join('')
  let sum = 0
  const relative = late.map((v, i) => { sum += v; return bar(start + i * gap + sum, 38, 26, 32, '#777', 3) }).join('')
  const fixed = late.map((v, i) => bar(start + i * gap + v, 124, 26, 32, '#f4f4f4', 3)).join('')
  return drawing(w, 196, 'Two rows of ten notes over an even grid. In the first row each delay adds to the next, so the notes slide away from the grid. In the second row every note stays beside its own line.', grid + text(0, 52, 'Wait after each note', { weight: 600 }) + text(0, 71, 'every delay is inherited', { size: 13, fill: '#8a8a8a' }) + text(0, 138, 'Fixed due times', { weight: 600 }) + text(0, 157, 'what shhh does', { size: 13, fill: '#8a8a8a' }) + relative + fixed, 'The same ten small delays, drawn far too large so that you can see them.')
})()

export const pedal = (() => {
  const x = ms => 150 + ms * 0.2, w = 1080, chords = [0, 1000, 2000, 2600], singles = [250, 500, 750, 1250, 1500, 1750]
  let body = text(0, 40, 'Notes', { weight: 600 }) + text(0, 116, 'Pedal key', { weight: 600 }) + text(0, 135, 'Space', { size: 13, fill: '#8a8a8a' })
  body += chords.map(ms => [0, 13, 26].map(d => bar(x(ms), 16 + d, ms === 2600 ? 170 : 90, 9, '#3fb774')).join('')).join('') + singles.map(ms => bar(x(ms), 29, 42, 9, '#f4f4f4')).join('')
  const down = [[0, 1000], [1040, 2000], [2040, 2600], [2640, 4450]]
  body += down.map(([a, b]) => bar(x(a), 100, (b - a) * 0.2, 30, '#8ca9d4', 3)).join('') + line(150, 131, w, 131, '#2b2b2b')
  body += chords.slice(1).map(ms => line(x(ms) + 4, 62, x(ms) + 4, 96, '#666', 1, 'stroke-dasharray="3 4"')).join('')
  body += text(x(2600) + 14, 84, 'up for 40 ms, so chords don\'t blur', { size: 13, fill: '#a8a8a8' })
  body += arrow([[x(3450), 158], [x(4450), 158]], '', {}) + text(x(3450), 180, 'the cutoff after the last note', { size: 13, fill: '#a8a8a8' })
  return drawing(w, 192, 'The pedal key goes down with the first note, comes up for 40 milliseconds at each new chord, and is let go after a silence.', body)
})()

export const midi = (() => {
  const body = box(0, 30, 170, 66, 'MIDI keyboard', 'any class of device') + box(0, 214, 170, 66, 'The plan', 'of the loaded sheet')
    + `<rect x="300.5" y="10.5" width="150" height="290" rx="6" fill="#f4f4f4"/>` + text(375, 145, 'Playback', { anchor: 'middle', weight: 600, fill: '#000' }) + text(375, 165, 'thread', { anchor: 'middle', weight: 600, fill: '#000' })
    + arrow([[170, 63], [300, 63]], 'note on, off, velocity', { y: 50 }) + arrow([[170, 247], [300, 247]], 'due times', { y: 236 })
    + box(600, 10, 180, 62, 'Natural', 'matching, Note Assist') + box(600, 122, 180, 62, 'Key output', 'scan codes, Shift, pedal') + box(600, 238, 180, 62, 'MIDI output', 'velocity, sustain, 88 keys')
    + arrow([[450, 41], [600, 41]], 'in Natural mode', { y: 32 }) + arrow([[450, 142], [600, 142]], 'Bridge to QWERTY', { y: 132 }) + arrow([[450, 166], [600, 166]], 'no output connected', { y: 185 }) + arrow([[450, 269], [600, 269]], 'output connected', { y: 259 })
    + arrow([[690, 72], [690, 122]], 'right keys', { x: 702, y: 101, anchor: 'start' })
    + box(910, 122, 168, 62, 'Your game', 'reads the keyboard') + box(910, 238, 168, 62, 'Synth or program', 'reads MIDI')
    + arrow([[780, 153], [910, 153]]) + arrow([[780, 269], [910, 269]])
  return drawing(1080, 312, 'A MIDI keyboard and the plan both lead into the playback thread. From there notes go to Natural mode, to the key output or to the MIDI output, and on to the game or to another program.', body)
})()
