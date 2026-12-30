import { cap, icon, source } from '../html.mjs'
import { drift, midi, pedal, sheetLayers, threads } from '../figures/playing.mjs'
import { measured } from '../measured.mjs'

export const chapters = here => `<nav class="chapters" aria-label="Technology">${[['', 'How it plays'], ['transcription/', 'How it hears'], ['problems/', 'Problems and answers']].map(([to, name]) => `<a href="~/technology/${to}"${to === here ? ' aria-current="page"' : ''}>${name}</a>`).join('')}</nav>`

const steps = [
  ['The original timing', 'A MIDI file or score brings its own, to the microsecond. For a text sheet it is the base delay plus the pauses for dashes and bar lines.'],
  ['Tempo and timing curve', 'A speed for the whole piece, and one that changes along the way.'],
  ['Extra time', 'Before chords and before runs.'],
  ['Rules', 'Such as "after a bar line, add 80 ms", from top to bottom.'],
  ['Your notes', 'What you set for a group, and then for a single note.'],
  ['Variation', 'Random, but from a fixed seed, so the preview and the performance agree.'],
  ['Limits', 'The shortest and longest gap allowed.'],
  ['Speed', 'From 25 to 400%, applied last.']
]

export const page = {
  path: 'technology/',
  kind: 'technology',
  title: 'How it plays',
  description: 'How shhh turns a line of text into key presses: reading a sheet, one timing plan, a playback thread with fixed due times, keyboard and MIDI output.',
  body: `<div class="page grid opening">${chapters('')}<h1>How shhh plays a sheet</h1><p class="lead">This page follows nine notes of a waltz from the sheet to the key presses. The figures are drawn from what the program does with them, and the file names link to the source.</p></div>
<div class="page">${sheetLayers}</div>

<section class="page grid piece-of"><h2>Reading the sheet</h2><div class="prose">
<p>Virtual piano sheets are plain text, and they come from forums, chats and shared boards. Many have a bracket that never closes or a character that isn't a key. shhh reads the text once from left to right. What it can't use is skipped and reported with its line and column, and the rest still plays.</p>
<p>Characters of the 61-key layout become notes from C2 to C7. <code class="mono"><i class="cb">[</i><i class="cn">tuo</i><i class="cb">]</i></code> is a chord, <code class="mono"><i class="rb">{</i><i class="rn">tuo</i><i class="rb">}</i></code> is a run, dashes and bar lines are kept as pauses in five lengths. A line that begins with <code>#</code> is a comment.</p>
${source('src/core/Notation.cpp')}</div></section>

<section class="page grid piece-of"><h2>The timing plan</h2><div class="prose">
<p>From the notes, shhh works out a plan: when each note starts, how long each of its keys stays down, and how a chord or run spreads. Playback, the preview, the viewers, the statistics and the MIDI export all use this plan.</p>
<p>The steps always come in the same order. Each one works on the result of the one before.</p>
<ol class="steps">${steps.map(([name, text]) => `<li><h3>${name}</h3><p>${text}</p></li>`).join('')}</ol>
<p>Times are kept in microseconds, and what is lost by rounding is carried over to the next note. A piece with thousands of notes ends when the file it came from ends.</p>
<p>The timing of a MIDI file only fits the notes it was made for. shhh stores a fingerprint of the text with it. If you edit the notation, the old timing is dropped instead of being applied to the wrong notes.</p>
${source('src/core/Timing.cpp')}</div></section>

<section class="page grid piece-of"><h2>The playback thread</h2><div class="prose">
<p>Windows and buttons are drawn by one thread, notes are played by another. The playback thread runs at the highest priority Windows gives a normal program and sleeps on a high-resolution timer until the next note is due. It is also the thread that hears your trigger key and your MIDI keyboard, so a press in Manual doesn't have to wait for the window either.</p>
<p>While something plays, shhh asks Windows not to slow its process down to save power. When nothing plays, the request is withdrawn and the thread sleeps.</p>
${source('src/core/PlaybackThread.cpp')}</div>
${threads}</section>

<section class="page grid piece-of"><h2>Due times</h2><div class="prose">
<p>The simplest autoplayer presses a key, waits, and presses the next one. Every small delay is then inherited by all notes that follow, and after a few minutes a piece is audibly behind. In shhh, the next note is due a fixed time after the last one <em>was due</em>, however late it really was.</p>
<p>In a test on ${measured.pc}, notes came about half a millisecond late on average, also with every core busy and the window frozen. Only after more than half a second, for example when the PC was asleep, does shhh begin to count anew.</p>
<p>Before each note, shhh looks at the window in front. If it isn't the program you chose as the target, playback pauses. The time that was left until the next note is kept.</p>
${source('src/core/AutoplayerEngine.h')}</div>
${drift}</section>

<section class="page grid piece-of"><h2>Pressing a key</h2><div class="prose">
<p>shhh sends ordinary keyboard input through Windows, as a keyboard would. It looks up each character in the keyboard layout of the game's own window, so a German or French layout works as well. All keys of a chord go to Windows in one call, and nothing else can come between them.</p>
<p>Black keys need ${cap('Shift')}. It goes down for that one key and up again right after, so a chord can mix white and black keys. If you hold Shift yourself, it is lifted for the white keys and put back.</p>
<p>Every press has a number. When its time is up, a key is only let go if that press was the last one. A late release can therefore never cut off a newer note. Whatever happens, no key stays down for longer than two minutes, and all of them come up when playback pauses, stops or fails.</p>
<p>shhh marks its own input, so its keyboard hook doesn't mistake it for yours.</p>
${source('src/core/Input.cpp')}</div></section>

<section class="page grid piece-of"><h2>The pedal</h2><div class="prose">
<p>Many games let notes ring while a pedal key is held. With Sustain on, shhh plays the pedal in the sheet on that key. It comes from the file the sheet was made of, or from the AI pianist of Smart Humanization. For a sheet without a pedal, the key goes down with a note and comes up for 40 milliseconds when a new chord begins, as a pianist would change the pedal. After a silence it is let go. For games where one press turns sustain on and the next one off, shhh presses the key once each time the pedal goes down or comes up.</p>
<p>If you switch to another window, the key is lifted there and pressed again when you come back.</p></div>
${pedal}</section>

<section class="page grid piece-of"><h2>Playing like a pianist</h2><div class="prose">
<p>A text sheet has no loudness and no pedal. Smart Humanization adds them with <a href="https://github.com/ArthurlotLi/machine_pianist">Machine Pianist</a>, a neural network trained on the MAESTRO dataset, recordings of pianists with the force of every key and every use of the pedal. It reads the whole piece forwards and backwards. For every key that goes down or up it answers with a velocity and how sure it is that the pedal is down.</p>
<p>shhh has its own code for this network, so there is nothing to install and most sheets take about a second. In the test piece, every velocity is the same as in the original program.</p>
<p>The random timing comes afterwards and follows <a href="https://github.com/vincerubinetti/midi-humanizer">MIDI Humanizer</a>. The order matters: with random timing in front of it, the loudness the AI chooses fits that of real pianists clearly worse. The pedal then moves along with the notes.</p>
<p>Before the sheet is replaced, shhh checks that no note is missing or out of order. The original is kept inside the sheet.</p>
${source('src/core/humanize/Humanize.cpp')}</div></section>

<section class="page grid piece-of"><h2>MIDI in and out</h2><div class="prose">
<p>MIDI input arrives on the playback thread and never takes a detour through the window. With the bridge on, each note presses its key in the game, and lets it go when you do. In Natural mode it is compared with the sheet first.</p>
<p>Once an output is connected, notes go there and no keys are pressed. Each note gets a velocity from the sheet, from a curve or from the speed of the music. The device can be a synthesizer, a music program, or a virtual port that shhh created with loopMIDI's driver.</p>
<p>Devices are looked up every two seconds. If one is unplugged, every note it had sounding is let go, and it is connected again when it is back.</p>
${source('src/core/MidiDevices.cpp')}</div>
${midi}</section>

<section class="page grid piece-of"><h2>Following a player</h2><div class="prose">
<p>In Natural mode you play and shhh compares. Keys that go down within 60 milliseconds of each other are one attempt, which is compared with the note you are on. A complete chord counts at once, part of one waits for the rest, and playing one of the next notes in full moves your place there.</p>
<p>With Note Assist, a wrong key is held back until the attempt is judged. The game then gets the right key once and never yours as well. The right key stays down until you let go of yours.</p>
${source('src/core/NaturalInput.cpp')}</div></section>

<div class="page grid onward"><a href="~/technology/transcription/"><span>Next</span><strong>How it hears</strong>${icon('next')}</a></div>`
}
