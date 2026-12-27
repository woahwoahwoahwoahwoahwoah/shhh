import { icon } from '../html.mjs'
import { measured } from '../measured.mjs'
import { site } from '../site.mjs'
import { chapters } from './playback.mjs'

const file = name => `<a href="${site.repo}/blob/main/${name}">${name.split('/').at(-1)}</a>`
const worst = Math.max(...measured.rows.map(r => r.worst)).toFixed(1)

const parts = [
  ['Timing', [
    ['The song slowly falls behind', 'If a player waits a fixed time after each key press, every tiny delay is passed on to everything that follows.', 'Notes have fixed due times, counted from when the last one was due. A late note never moves the next. What rounding takes away is given to the next note.', 'src/core/AutoplayerEngine.h'],
    ['It stutters when the PC is busy', 'If notes are played by the same thread that draws the window, a long list or an opening menu is heard as a gap.', `Notes have a thread of their own at the highest priority of a normal program, and a high-resolution timer. In the test above they were about half a millisecond late on average, and ${worst} ms at most.`, 'src/core/PlaybackThread.cpp'],
    ['MIDI files lose their feel', 'Text has no room for rhythm. If only the text of a MIDI file is kept, chords become blocks and every note gets the same length.', 'The text is only for reading. Beside it, shhh keeps the start of every note in microseconds and a length and velocity for every key, also inside a chord.', 'src/core/Midi.cpp']
  ]],
  ['Keys', [
    ['Keys get stuck', 'A pause, an error or a second press at the wrong moment leaves a key down, and the game keeps playing it.', 'Each press has a number, and only the last press of a key may let it go. All keys come up when playback pauses, stops, ends or fails. No key stays down longer than two minutes.', 'src/core/Input.cpp'],
    ['Repeated notes disappear', 'When the same key is due again while it is still down, the game sees one long note.', 'The key is let go a moment before it plays again. If you prefer one held note, No Doubles does that.', 'src/core/AutoplayerEngine.h'],
    ['Black keys come out white', 'They need Shift. If Shift is held for a whole chord, its white keys change as well. Other keyboard layouts put the characters elsewhere.', 'Shift goes down for one key at a time. Every key is looked up in the layout of the game\'s own window, and a chord is sent in one piece.', 'src/core/Input.cpp'],
    ['Notes are typed into the chat', 'You change windows for a second, and the rest of the song lands in a browser or a message.', 'Choose your game as the target, and shhh checks before every note that it\'s still in front. If it isn\'t, playback pauses, and goes on when you come back.', 'src/core/Autoplayer.cpp'],
    ['The player hears itself', 'A program that watches the keyboard also sees the keys it sends, and may take them for yours.', 'shhh marks its own input and ignores it. That is also why the recorder can tell your notes from its own.', 'src/core/Input.cpp']
  ]],
  ['Sheets', [
    ['One bad bracket, and nothing plays', 'Sheets are typed by people, and a missing bracket is common.', 'The rest of the sheet plays. The mistake is underlined with its line and column, and the editor explains it.', 'src/core/Notation.cpp'],
    ['Notes beyond the keyboard vanish', 'A game has 61 keys, a piano has 88. Transposing pushes even more notes off the edge.', 'They move by whole octaves to where they fit and are marked, so the melody keeps every note. On a MIDI output they play at their real pitch.', 'src/core/OctaveMarks.cpp'],
    ['An edit ruins the timing', 'After a change in the middle, the stored times no longer belong to the notes behind it.', 'The timing carries a fingerprint of the text it was made for. Edits in the Visual Viewer move the times along. After any other edit the old timing isn\'t used.', 'src/core/NoteEdit.cpp']
  ]],
  ['MIDI', [
    ['A device goes missing', 'A cable comes loose, and the program has to be restarted or a note hangs forever.', 'shhh looks for devices every two seconds. If one goes, its notes are let go first, and it is connected again when it returns.', 'src/core/MidiDevices.cpp'],
    ['Playing by MIDI needs a second program', 'If the bridge from MIDI to key presses is a separate program, two programs press keys and neither knows what the other holds.', 'The bridge is built in, and uses the same key output with the same care for stuck keys. Natural mode follows it as your playing.', 'src/core/MidiDevices.cpp']
  ]],
  ['Transcription', [
    ['Wrong notes look as sure as right ones', 'A list of notes doesn\'t tell you where to look.', 'Each note has a confidence with a reason, such as an overtone of a louder note. The recording and the notes play side by side, so you can hear the difference.', 'src/core/audio/Analysis.cpp'],
    ['Voices turn into notes', 'A network that hears pitch also hears singing, speech and strings.', 'The Listening floater checks for each note whether it starts, fades and holds its pitch like a struck string.', 'src/core/audio/PianoCheck.cpp'],
    ['Your recording goes to a server', 'If a tool uploads the file to work on it, you can\'t tell where it ends up.', 'Both engines run on your PC. You can unplug the network and still read a recording.', 'src/core/audio/AudioJob.cpp']
  ]],
  ['Everyday use', [
    ['It takes the keyboard away', 'You change a setting in the middle of a song, and the next key goes to the wrong window.', 'The compact window and the floaters don\'t take the keyboard when you click them. Only a text field does, and it gives it back.', 'src/ui/components/FocusKeeper.cpp'],
    ['It keeps the PC busy', 'An animated window that draws all the time takes power from the game in front of it.', 'shhh draws when something moves. The keys of a piano at rest are kept as pictures, hidden windows draw nothing, and an animated background stands still behind your game.', 'src/ui/viewer/PianoKeyboard.cpp'],
    ['An update breaks it', 'A download is cut off or a file is locked, and the program no longer starts.', 'An update has to match the checksum from GitHub. The old files are kept until the new version has opened, and are put back if it doesn\'t.', 'src/core/update/Install.cpp']
  ]]
]

export const page = {
  path: 'technology/problems/',
  kind: 'technology problems',
  title: 'Problems and answers',
  description: 'Common problems of piano autoplayers, from drifting tempo to stuck keys, and what shhh does about each of them.',
  body: `<div class="page grid opening">${chapters('problems/')}<h1>What goes wrong in autoplayers</h1><p class="lead">Drifting tempo, stuck keys, notes in the chat window: these are the reasons shhh is built the way it is. Each answer names the file it can be read in.</p></div>
<section class="page grid piece-of proof"><h2>How late is a note?</h2><div class="prose"><p>shhh's test program plays ${measured.notes.toLocaleString('en-US')} chords and notes, one every ${measured.gap} milliseconds, and records how late each of them was. This was on ${measured.pc}.</p></div>
<div class="table wide-table"><table><thead><tr><th scope="col">Condition</th><th scope="col">Late on average</th><th scope="col">Latest note</th></tr></thead><tbody>${measured.rows.map(r => `<tr><th scope="row">${r.what}</th><td>${r.average.toFixed(2)} ms</td><td>${r.worst.toFixed(1)} ms</td></tr>`).join('')}</tbody></table>
<p class="note">Run it yourself with <code>SHHH_TEST_ONLY=pace</code>. <a href="${site.repo}#tests">The README</a> says how.</p></div></section>
${parts.map(([name, rows], i) => `<section class="page grid ledger"><h2>${name}</h2><div class="rows">${rows.map(([what, why, how, where]) => `<article><h3>${what}</h3><p class="why">${why}</p><div class="how"><p>${how}</p><p class="file">${file(where)}</p></div></article>`).join('')}</div></section>`).join('')}
<div class="page grid onward"><a href="~/download/"><span>Try it</span><strong>Download shhh</strong>${icon('next')}</a></div>`
}
