import { cap, escape, icon, mark, sheet, shot } from '../html.mjs'
import { measured } from '../measured.mjs'
import { site } from '../site.mjs'

const layoutKeys = '1!2@34$5%6^78*9(0qQwWeErtTyYuiIoOpPasSdDfgGhHjJklLzZxcCvVbBnm'
const steps = [0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6]
const black = n => [1, 3, 6, 8, 10].includes(n % 12)
const board = [...layoutKeys].map((c, n) => `<i class="${black(n) ? 'b' : 'w'}" style="--n:${7 * Math.floor(n / 12) + steps[n % 12]}"><b>${escape(c)}</b></i>`).join('')

const opening = `
<section class="player" id="player" aria-labelledby="headline">
<div class="page stage">
<canvas class="roll" aria-hidden="true"></canvas>
<div class="pitch">
<h1 id="headline"><span>Virtual piano autoplayer</span> <span>for Windows</span></h1>
<p>shhh is free and plays sheets in Roblox and other piano games, with the pedal and the touch of a pianist. You can also set the rhythm yourself or play along on your own keyboard, and make sheets from MIDI files, scores, recordings and videos.</p>
<div class="actions"><a class="button main" href="${site.latest}" data-asset>${icon('download')}Download for Windows</a><a class="button" href="${site.repo}">${mark}GitHub</a></div>
<p class="fine">Version <span data-version>${site.version}</span> for Windows 10 and 11, 64-bit. Open source.</p>
</div>
<div class="board">${board}</div>
<div class="desk" role="group" aria-label="A small version of shhh's player">
<div class="piece"><strong>Waltz in A minor</strong><span>Frédéric Chopin</span></div>
<div class="sheetline"><div class="strip" aria-hidden="true"></div><p class="say" role="status"></p></div>
<fieldset class="modes"><legend class="hidden">Mode</legend>
<label><input type="radio" name="mode" value="automatic"><span>Automatic</span></label>
<label><input type="radio" name="mode" value="manual" checked><span>Manual</span></label>
<label><input type="radio" name="mode" value="natural"><span>Natural</span></label>
</fieldset>
<button class="act" type="button"><kbd><b>=</b>${icon('play')}</kbd><span>Next note</span></button>
<button class="mute" type="button" aria-pressed="false" aria-label="Mute">${icon('sound')}${icon('silent')}</button>
</div>
</div>
</section>`

const touches = [
  ['Pedal', 'The AI presses and lifts the sustain pedal along with the music, like a pianist\'s foot. You hear it in the game with Sustain on, and on a MIDI output.', '#pedal'],
  ['Velocity', 'Every key gets a loudness of its own, also inside a chord, so phrases can swell and fade. You hear it on a MIDI output.', '#velocity'],
  ['Timing', 'The music runs ahead and falls behind a little, and notes start and end a few milliseconds off, as they do under real hands.', '#midi-randomization'],
  ['For every sheet', 'One switch humanizes each sheet as soon as you load it. Most take about a second, and the original always stays in the sheet.', '#humanize-every-sheet']
]

const pianist = `
<section class="bring" aria-labelledby="pianist">
<div class="page grid"><h2 id="pianist">It plays like a pianist</h2><p class="lead">A sheet only says which notes to play. It doesn't say how loud they are, when the pedal goes down or where a pianist takes a little time. Smart Humanization adds all of that, with an AI trained on recordings of real pianists. That sets shhh apart from an autoplayer that only presses keys in time.</p></div>
<figure class="page">${shot('smart-humanization', 'The Smart Humanization page with Chopin\'s Waltz in A minor: the humanized notes over the original ones, with velocity and pedal below', { sizes: '100vw' })}<figcaption>Chopin's Waltz in A minor. The outlines are the notes as written, the filled bars are how shhh plays them. Below are the loudness of every note and the pedal, which the AI pressed 39 times in two minutes.</figcaption></figure>
<div class="page grid"><dl>${touches.map(([name, text, to]) => `<div><dt><a href="~/docs/smart-humanization/${to}">${name}</a></dt><dd>${text}</dd></div>`).join('')}</dl></div>
</section>`

const score = [['u', 0], ['[6p]', 500], ['a', 750], ['[etus]', 1000], ['[etus]', 1500], ['[2d]', 2000], ['f', 2250], ['[eyig]', 2500], ['[eyi]', 3000]]
const human = [0, 540, 800, 1050, 1570, 2030, 2330, 2560, 3090]
const span = 3500
const lane = (name, items) => `<div class="lane"><span class="who">${name}</span><div class="line">${items.map(([text, at, kind]) => `<span class="tick ${kind || ''}" style="--at:${(at / span * 100).toFixed(2)}%">${text}</span>`).join('')}</div></div>`
const notes = times => score.map(([text, at], i) => [sheet(text), times ? times[i] : at])
const natural = score.map(([text], i) => [i === 4 ? 'et<em>i</em>s' : escape(text.replace(/[[\]]/g, '')), human[i], 'typed'])

const ways = `
<section class="ways page grid" aria-labelledby="ways">
<h2 id="ways">Automatic, Manual and Natural</h2>
<div class="way">
<div class="told"><h3>Automatic</h3><p>Press Start and shhh plays the whole sheet. If you choose your game as the target, it pauses when you leave the game.</p></div>
<div class="lanes">${lane('You press', [['F1', 0, 'cap']])}${lane('The game gets', notes())}</div>
</div>
<div class="way">
<div class="told"><h3>Manual</h3><p>Press one key for every note. You set the rhythm, and shhh takes the notes from the sheet.</p></div>
<div class="lanes">${lane('You press', human.map(at => ['=', at, 'cap']))}${lane('The game gets', notes(human))}</div>
</div>
<div class="way">
<div class="told"><h3>Natural</h3><p>You play the sheet yourself. shhh marks every note as right or wrong, and Note Assist can correct wrong keys.</p></div>
<div class="lanes">${lane('You press', natural)}${lane('The game gets', notes(human))}</div>
</div>
<p class="more"><a class="arrow" href="~/docs/playback/">How the modes work ${icon('next')}</a></p>
</section>`

const spots = [
  ['Modes and keys', 'Choose the mode here. F1 starts and \\ pauses, also while the game is in front.', '23.5%', '28.6%', '39.1%', '18.2%'],
  ['The sheet', 'Notes that were played fade out. Click any note to go on from there, and drag the lower edge to see more.', '23.5%', '47.4%', '39.1%', '40%'],
  ['The timeline', 'Where you are in the piece. Drag it, or loop the bars you want to hear again.', '23.5%', '89.5%', '39.1%', '10%'],
  ['The Session box', 'Speed and pitch, MIDI devices, the queue and where the notes go, in five tabs.', '65.6%', '26%', '29.5%', '9.6%'],
  ['Configured or Original', 'Play a sheet as it is written, or with your Note Configuration.', '65.6%', '60.4%', '29.5%', '17%']
]

const tour = `
<section class="tour page grid" aria-labelledby="tour">
<div class="told">
<h2 id="tour">The Autoplayer page</h2>
<ol>${spots.map(([name, text]) => `<li tabindex="0"><h3>${name}</h3><p>${escape(text)}</p></li>`).join('')}</ol>
</div>
<figure>
<div class="view"><div class="inner">${shot('autoplayer', 'The Autoplayer playing Chopin\'s Waltz in A minor: the sheet with played notes faded on the left, the Session box with its settings on the right', { sizes: '(min-width: 1000px) 70vw, 96vw' })}${spots.map(([, , x, y, w, h], i) => `<span class="spot" style="left:${x};top:${y};width:${w};height:${h}"><b>${i + 1}</b></span>`).join('')}</div></div>
</figure>
</section>`

const sources = [
  ['A MIDI file', 'Every note, length, velocity and tempo change of the file, to the microsecond.', 'transcription/#midi-importer'],
  ['A MuseScore score', 'Read as written, with its repeats played out, its ornaments and its dynamics. MusicXML too.', 'transcription/#librescore'],
  ['Printed music', 'A PDF, digital or scanned. The page stays beside the notes, so you can check them.', 'transcription/#pdf-transcriber'],
  ['A recording', 'Heard note by note by a network trained for piano. Notes it is unsure of are marked. A YouTube link works too.', 'audio-reader/'],
  ['A video of lit keys', 'shhh finds the keyboard in the picture and follows every key from lit to dark, in a file or from a YouTube link.', 'transcription/#synthesia-video-reader'],
  ['Sound from your PC', 'The Listening floater writes a sheet while a video or a song plays.', 'listening-floater/'],
  ['The Sheet Library', 'Search more than 30,000 community sheets and 3,000 scores, also without a connection.', 'sheet-library/']
]

const bring = `
<section class="bring" aria-labelledby="bring">
<div class="page grid"><h2 id="bring">Making and finding sheets</h2><p class="lead">shhh can make a sheet from the sources below. The work is done on your own PC.</p></div>
<figure class="page">${shot('audio-roll', 'Forty seconds of a recording as a waveform, and below it every note that was heard, drawn on a piano roll', { sizes: '100vw' })}<figcaption>Forty seconds of Handel's Passacaglia in the Audio Reader. Bright bars are the 278 notes it wrote down, the haze behind them is how strongly each key was heard.</figcaption></figure>
<div class="page grid"><dl>${sources.map(([name, text, to]) => `<div><dt><a href="~/docs/${to}">${name}</a></dt><dd>${text}</dd></div>`).join('')}</dl></div>
</section>`

const most = 18
const punctual = `
<section class="punctual page grid" aria-labelledby="punctual">
<div class="told">
<h2 id="punctual">How late notes are</h2>
<p>Notes are played by a separate thread at the highest priority Windows gives a normal program, so a slow window doesn't delay them. Each note has a fixed due time, and a late note doesn't push back the next.</p>
<p>These figures were measured on ${measured.pc}, with a chord or a note every ${measured.gap} milliseconds.</p>
<p><a class="arrow" href="~/technology/">How shhh keeps time ${icon('next')}</a></p>
</div>
<figure>
<table>
<caption class="hidden">How late notes were, in milliseconds</caption>
<thead><tr><th scope="col">Condition</th><th scope="col">On average</th><th scope="col">Latest note of ${measured.notes.toLocaleString('en-US')}</th></tr></thead>
<tbody>${measured.rows.map(row => `<tr><th scope="row">${row.what}</th><td>${row.average.toFixed(1)} ms</td><td${row.worst / most > 0.6 ? ' class="far"' : ''} style="--to:${(row.worst / most * 100).toFixed(1)}%;--mid:${(row.average / most * 100).toFixed(1)}%"><i></i><b${row.worst / most > 0.6 ? ' class="in"' : ''}>${row.worst.toFixed(1)} ms</b></td></tr>`).join('')}</tbody>
</table>
<figcaption>The line marks 16.7 ms, the time one picture stays on a 60 Hz screen. You can run the same test yourself: it is the group <code>pace</code> in shhh's test program.</figcaption>
</figure>
</section>`

const windows = `
<section class="windows page grid" aria-labelledby="windows">
<div class="told">
<h2 id="windows">Compact window and floaters</h2>
<p>The compact window has the player, the library, your settings and the Audio Reader in the width of a phone. It never takes the keyboard. Change a setting, and the next key you press still goes to your game.</p>
<p>Floaters show one thing each: the next note, a piano with falling notes, the sheet itself. Open as many as you like and hide them all with one shortcut.</p>
<p><a class="arrow" href="~/docs/floaters/">All eleven floaters ${icon('next')}</a></p>
</div>
<div class="pile">
${shot('compact-play', 'The compact window with the player, its notes and a waveform of the sheet', { name: 'one', sizes: '392px' })}
${shot('floater-piano', 'The Piano floater: notes falling onto a lit keyboard', { name: 'two', sizes: '560px' })}
${shot('floater-viewer-mini', 'The Visual Viewer floater as a mini sheet', { name: 'three', sizes: '360px' })}
${shot('floater-next-note', 'The Next note floater', { name: 'four', sizes: '320px' })}
</div>
</section>`

const looks = `
<section class="looks" aria-labelledby="looks">
<div class="page grid"><h2 id="looks">Themes</h2><p class="lead">There are three built-in themes: Onyx, Midnight and White. In the Theme Editor you can change the colors, the corners and the background picture, and save the result as a file to share.</p></div>
<figure class="page strips">
<div>${shot('autoplayer-onyx', 'shhh in Onyx, true black', { sizes: '100vw' })}</div>
<div>${shot('autoplayer-midnight', 'shhh in Midnight, dark graphite', { sizes: '100vw' })}</div>
<div>${shot('autoplayer-white', 'shhh in White', { sizes: '100vw' })}</div>
</figure>
</section>`

const end = `
<section class="end page grid" aria-labelledby="end">
<img class="serpent" src="~/assets/serpent.webp" width="512" height="512" alt="" loading="lazy">
<div class="told">
<h2 id="end">Get started</h2>
<p>Unpack the zip, start shhh and search for a song. There is no account, no advertising and no paid version. shhh sends ordinary key presses. It doesn't inject code into a game or read its memory. The source code is on GitHub.</p>
<div class="actions"><a class="button main" href="${site.latest}" data-asset>${icon('download')}<span>Download shhh <span data-version>${site.version}</span></span></a><a class="button" href="~/docs/getting-started/">Getting started</a></div>
</div>
</section>`

export const page = {
  path: '',
  kind: 'home',
  title: 'shhh: the virtual piano autoplayer for Windows',
  description: 'shhh plays piano sheets in Roblox and other universal piano games, with the pedal and the touch of a real pianist, follows you when you play yourself, and writes new sheets from MIDI files, scores, recordings and videos. Free and open source.',
  body: opening + pianist + ways + tour + bring + punctual + windows + looks + end
}
