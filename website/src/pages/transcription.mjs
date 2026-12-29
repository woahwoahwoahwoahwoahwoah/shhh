import { icon, shot, source } from '../html.mjs'
import { attacks, live, soundLayers, video } from '../figures/hearing.mjs'
import { chapters } from './playback.mjs'

export const page = {
  path: 'technology/transcription/',
  kind: 'technology',
  title: 'How it hears',
  description: 'How shhh turns recordings, live sound, printed pages and videos into sheets: neural networks on your own PC, onsets, beats, doubts and MIDI.',
  body: `<div class="page grid opening">${chapters('transcription/')}<h1>How shhh turns sound into a sheet</h1><p class="lead">This page follows six seconds of a recording step by step. Recordings are read on your PC and aren't sent anywhere.</p></div>
<div class="page">${soundLayers}</div>

<section class="page grid piece-of"><h2>Two engines</h2><div class="prose">
<p>The <strong>Shhh Audio Engine</strong> is a transformer network made for piano, based on Transkun by Yujia Yan. It is compiled into shhh with its own routines for matrix arithmetic, so there is no Python and no second program. The <strong>Legacy</strong> engine is Basic Pitch by Spotify, a small network that reads a song in seconds. The Listening floater uses it while the music plays.</p></div>
<div class="table wide-table"><table><thead><tr><th scope="col"></th><th scope="col">Shhh Audio Engine</th><th scope="col">Legacy</th></tr></thead><tbody>
<tr><th scope="row">Sound</th><td>44,100 samples a second</td><td>22,050 samples a second, one channel</td></tr>
<tr><th scope="row">Looks at</th><td>16 seconds at a time, a new window every 14</td><td>2 seconds at a time, in frames of 11.6 ms</td></tr>
<tr><th scope="row">Gives</th><td>Start, release and force of every note, and the pedal</td><td>How strongly each of 88 keys sounds and starts</td></tr>
<tr><th scope="row">Runs on</th><td>The processor, with AVX2 where it has it</td><td>The processor, through ONNX Runtime</td></tr>
<tr><th scope="row">Needs</th><td>About 1 GB of memory</td><td>The Microsoft Visual C++ Redistributable</td></tr>
</tbody></table></div></section>

<section class="page grid piece-of"><h2>Notes and confidence</h2><div class="prose">
<p>With the Legacy engine, a note begins where the start of a key is heard clearly enough, and ends when the key no longer sounds. A faint second start on a key that never stopped sounding counts as the same note. The Shhh Audio Engine gives whole notes, and the other engine is asked for a second opinion.</p>
<p>Every note gets a confidence with a reason: the start was faint, it is very short, or it may only be an overtone of a louder note an octave or a twelfth below. Doubtful notes are marked in the timeline, and shhh asks before they go into a sheet. What made a recording hard is said in plain words, such as clipping, a very quiet sound or many notes at once.</p>
${source('src/core/audio/Analysis.cpp')}</div></section>

<section class="page grid piece-of"><h2>The beat, MIDI and the sheet</h2><div class="prose">
<p>The tempo comes from how regularly notes start. Each beat is then placed where notes really fall, by dynamic programming over the whole recording, so the grid can follow a player who speeds up. Low notes tell whether there are three or four beats to a bar.</p>
<p>The result is a MIDI file with a tempo map, which is written and read back once as a test. The sheet is made from it by the same importer that reads any other MIDI file. Keys that start within 30 milliseconds of each other become a chord, and each keeps its own time.</p>
${source('src/core/audio/AudioMidi.cpp')}</div></section>

<section class="page grid piece-of"><h2>Listening while it plays</h2><div class="prose">
<p>The Listening floater records what Windows sends to your speakers and follows when you change the device. Three threads share the work. One only collects sound, so nothing is lost when the others are busy. One reads new notes every 0.4 seconds and shows them within a second. The third follows with the better engine, a window of 16 seconds at a time, and puts its more exact notes in place. After you press Stop, only the last seconds are left for it.</p>
${source('src/core/audio/LiveListener.cpp')}</div>
${live}</section>

<section class="page grid piece-of"><h2>Telling a piano from other sounds</h2><div class="prose">
<p>A video has speech, a game has effects, and a song has a band. For each note it heard, shhh goes back to the sound and follows the note's overtones for about half a second. It measures how much they rise when the note starts, how evenly they fade and how steady their pitch is. Then neighbors within four seconds vote, because a single odd note in a piano piece is probably a piano note, and a single good one inside speech probably isn't.</p>
<p>This has limits. A guitar or a music box is struck and fades much like a piano, and a quiet piano inside a full band can be missed.</p>
${source('src/core/audio/PianoCheck.cpp')}</div>
${attacks}</section>

<section class="page grid piece-of"><h2>Printed music</h2><div class="prose">
<p>The PDF Transcriber runs Audiveris, an open source program for music recognition that comes with shhh. shhh does the work around it. Before, it straightens scanned pages, lifts faint print and removes specks. Afterwards it reads the tempo marks itself with Windows' text recognition, twice at different sizes, because small marks are often missed at one of them.</p>
<p>Every bar is checked against its time signature. If most bars don't fit, the time signature was probably misread, so shhh covers it, reads the pages again and keeps the better result. Time is counted in exact fractions of a beat and never rounded.</p>
${source('src/core/transcribe')}</div>
<figure class="bleed">${shot('pdf-transcriber', 'The PDF Transcriber with a printed page, a box around every recognized note, and the details of the selected one')}</figure></section>

<section class="page grid piece-of"><h2>Videos of keys</h2><div class="prose">
<p>For Synthesia videos, shhh first finds the keyboard in the picture: its edges, every white and black key, and from their pattern which notes they are. It says how sure it is and asks you to look when something can't be told, such as the octave of a keyboard that is cut off.</p>
<p>Then each key is followed from lit to dark. If the video has sound, it is read as well. Picture and sound are shifted until they agree. The key and the hand come from the picture, the exact moment and the force from the sound.</p>
${source('src/core/video')}</div>
${video}</section>

<section class="page grid piece-of"><h2>Scores</h2><div class="prose">
<p>shhh has its own readers for MuseScore 2, 3 and 4 and for MusicXML. They work out the order in which repeats, endings and codas are played, and turn ornaments, arpeggios, swing, pauses and dynamics into notes with times and force, as MuseScore does.</p>
${source('src/core/transcribe/MuseScore.cpp, Figures.cpp, Roadmap.cpp')}</div></section>

<div class="page grid onward"><a href="~/technology/problems/"><span>Next</span><strong>Problems and answers</strong>${icon('next')}</a></div>`
}
