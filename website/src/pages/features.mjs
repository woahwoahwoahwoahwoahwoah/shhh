import { icon, shot } from '../html.mjs'
import { site } from '../site.mjs'

const groups = [
  ['playing', 'Playing a sheet', 'Three modes, and everything you need to steer a piece without leaving the game.', [
    ['Automatic', 'Press Start and the whole sheet plays, timed by the sheet or by your own settings. A countdown gives you time to change windows.'],
    ['Manual', 'Each press of one key plays the next note, chord or run. You decide the rhythm, so a hard piece needs one finger.'],
    ['Natural', 'You play on your own keyboard or MIDI keyboard. shhh follows, marks each note right or wrong and keeps your place.'],
    ['Hold to play', 'Notes only play while you hold a key. In Manual it carries you through a fast passage, and you take over again when you let go.'],
    ['Play with any keys', 'Press any keys in rhythm and the right notes come out. Keys pressed together count as one press.'],
    ['Key Repeater', 'Holding a key plays on through the sheet or repeats a note, as fast as you set it.'],
    ['Speed and tempo', 'From 25 to 400%, or in beats per minute. It changes at once, also in the middle of a chord.'],
    ['Transpose and octave', 'Move a piece by semitones or octaves. Notes that would fall off the keyboard come back by whole octaves.'],
    ['Smart Transpose', 'Moves every note a keyboard can\'t reach to the nearest octave that has it, in what you see and in what you hear.'],
    ['Timeline and loops', 'Click any note to go on from there. Loop a few bars to practice them, or the whole sheet.'],
    ['Queue', 'Sheets that play one after another. Drag them into order, or let shhh wait after each one.'],
    ['Schedule', 'Automatic can start by itself after ten seconds or an hour, with a countdown you can cancel.'],
    ['Sustain', 'Holds the game\'s pedal key with the music, and lifts it for a moment at each chord so they don\'t blur. Or holds it from the first note to the last.'],
    ['Playback profiles', 'How long keys stay down and how often each is struck. Slow helps games that miss quick keys.'],
    ['No Doubles', 'A key that is still down is held on instead of being struck again.'],
    ['Target window', 'Notes go to whatever is in front, or only to the program you choose. If you leave it, playback pauses.'],
    ['Auto Resume', 'When a pause came from leaving the game, playing goes on once the game is back.'],
    ['Keys that work in the game', 'Start, pause, restart, step back and repeat, without switching windows. Up to three keys for each.']
  ]],
  ['sound', 'How it sounds', 'A sheet played with perfectly even gaps sounds like a machine. Note Configuration shapes every gap, spread and length, separately for each mode.', [
    ['Original or Configured', 'One switch between the sheet as written and your own timing, while it plays.'],
    ['Delay patterns', 'Write 40;60;80 for three gaps in turn or 30-50 for a value in between. Patterns work for gaps, chords and runs.'],
    ['Chord spread and run spacing', 'Chords can roll upward like a harp, runs can hurry or take their time.'],
    ['Variation', 'Small random differences between notes. The same seed is used in the preview, so you hear what you saw.'],
    ['Note length', 'As written, a fixed time, until the next note, or a short tap.'],
    ['Timing curve', 'A speed that changes through the piece. Draw it, or pick slowing down, speeding up or faster in the middle.'],
    ['Rules', 'Change timing only where a condition is met, such as after a bar line, on chords or on every fourth note.'],
    ['Sections', 'Mark an intro or a chorus and give it a profile of its own.'],
    ['Repeated phrases', 'shhh finds phrases that come back and can time every return alike.'],
    ['Humanization', 'Missed notes, slips, hesitations and a drifting tempo, if you want them. More of them where a passage is hard.'],
    ['Single notes', 'Give one note, a selection or a group its own delay, length, speed, velocity or number of strikes.'],
    ['Profiles and preview', 'Built-in profiles to start from, your own to keep, share and compare. The preview shows the first notes before and after.']
  ], ['note-configuration', 'The Note Configuration page with the Automatic settings and a preview of the first notes']],
  ['assist', 'Help while you play', 'Natural mode is for people who want to play themselves and still sound right.', [
    ['Note Assist', 'A wrong key is kept from the game and the sheet\'s note plays in its place, for as long as you hold yours. The game never gets both.'],
    ['As much help as you want', 'Every wrong key put right, or only near misses. For single notes, chords or both.'],
    ['Upper and lower case', 'Count e and E as the same note, or have the sheet\'s case played whatever you pressed.'],
    ['Playing ahead', 'Skip a few notes and shhh finds your place again.'],
    ['Feedback', 'Right, wrong, assisted and skipped notes each look different, in the sheet and in the viewers.']
  ]],
  ['find', 'Finding music', 'The Sheet Library brings together what the community has shared, and keeps it on your PC.', [
    ['Community sheets', 'More than 30,000 sheets from over 200 public Trello boards. Search by title or arranger, by category or by format.'],
    ['Your own boards', 'Add the link of any public Trello board, and its sheets join the others.'],
    ['Works offline', 'Everything that was read stays on your PC. shhh asks once a day which boards changed, and reads only those.'],
    ['MIDI files on cards', 'A card with a MIDI file opens in the MIDI Importer, with its tracks to choose.'],
    ['Sheets with mistakes', 'A sheet whose brackets don\'t close is marked, with the place underlined and a copy ready to correct.'],
    ['MuseScore scores', 'Search more than 3,000 openly licensed scores and turn one into a sheet on the same page.'],
    ['musescore.com', 'Opens your search in your browser. A score you save there is noticed and offered for conversion.']
  ], ['sheet-library', 'The Sheet Library with a search for Chopin: more than a thousand sheets from community boards']],
  ['make', 'Making sheets', 'Five tools and a floater turn other things into sheets. All of them work on your PC, and no file is sent anywhere.', [
    ['MIDI Importer', 'Choose tracks, leave out drums, see the sheet before it is made. Timing is kept to the microsecond.'],
    ['LibreScore', 'Opens MuseScore 2, 3 and 4 files and MusicXML. Repeats, ornaments, swing and dynamics play as in MuseScore.'],
    ['PDF Transcriber', 'Reads printed piano music with Audiveris, straightens scans first and shows the page beside the notes.'],
    ['Audio Reader', 'Hears a recording with a network trained for piano, or with a quicker one for a first look.'],
    ['Listen to this PC', 'Writes down the piano in a video, a song or a game while it plays, and leaves out voices and other instruments.'],
    ['Synthesia Video Reader', 'Finds the keyboard in a video, follows every lit key, and listens to the sound as well.'],
    ['Check notes', 'A second look by other evidence. It suggests changes and never makes them for you.'],
    ['49, 61, 76 or 88 keys', 'Notes beyond your choice move in by octaves. The original pitch is kept for a MIDI output.']
  ], ['librescore', 'The LibreScore page with Bach\'s Goldberg Variations opened: 35,536 notes in 990 measures']],
  ['sheets', 'Your own sheets', 'Every sheet you add is a plain file on your PC, with its history.', [
    ['Three editors', 'Drag notes on a timeline, type plain text, or drag and right-click the text itself. All three share one undo.'],
    ['Search, tags, favorites', 'Find a sheet by title, author or tag, sort it your way, and page through long lists.'],
    ['Collections', 'Group sheets for practice or for a composer. One sheet can be in many.'],
    ['Versions', 'Every change is kept. Compare an old version line by line and bring it back.'],
    ['Auto-save and recovery', 'Changes are stored as you make them, and unsaved text is offered back after a crash.'],
    ['Import', 'Text, shhh\'s own files and MIDI, several at once. Text dragged from a website is read for the sheet in it.'],
    ['Export', 'With all settings, as plain text, or as a MIDI file timed as it plays.'],
    ['Transpose a sheet', 'Moves the written notes for good, while brackets, runs and note settings stay in place.'],
    ['Settings per sheet', 'Let each sheet remember its speed, pitch, mode and profiles.']
  ], ['sheets', 'The Sheets page with Brahms\' Hungarian Dance No. 5 open']],
  ['see', 'Seeing the notes', 'The same plan that plays is the one you look at.', [
    ['Visual Viewer', 'Every note on a timeline, with the whole piece as a waveform above it. Edit notes there, and read why each one plays when it does.'],
    ['Piano Visualizer', 'Notes fall onto a piano or rise from it. Five key styles, your own colors, glow and speed.'],
    ['Partial and Full', 'The notes around you, or the whole sheet at a height you choose.'],
    ['Octave marks', 'A small +1 or (−1) shows where a note sounds in another octave than its key.'],
    ['Statistics', 'The usual gap, busy and quiet passages, repeated phrases, and how evenly you played it yourself.'],
    ['Playback History', 'What you played, when, for how long and how far. Keep it for good, for a week, or not at all.'],
    ['Focus Mode', 'Only the sheet and the player.']
  ], ['visual-viewer-edit', 'The Visual Viewer while editing: four selected notes, the waveform of the whole piece above and the note panel on the right']],
  ['over', 'Over the game', 'shhh is made to be used while another window is in front.', [
    ['Compact window', 'The player, the library, your settings and the Audio Reader in one small window that never takes the keyboard.'],
    ['Eleven floaters', 'Visual Viewer, next note, current sheet, session, piano, listening, recorder, sheet library, my sheets, collections, transpose and octave.'],
    ['Hide them all', 'One shortcut hides every floater and brings it back, also while the game is in front.'],
    ['Hidden from recordings', 'Floaters can stay out of recordings and streams while you still see them.'],
    ['Clicks pass through', 'Lock a floater in place and let clicks go to the game behind it.'],
    ['Notifications', 'Paused, finished, saved: small messages in the corner that never take the keyboard.'],
    ['Tray', 'Close the window and your keys keep working.']
  ], 'floaters'],
  ['midi', 'MIDI', 'For games and programs that listen to MIDI, and for people with a MIDI keyboard.', [
    ['MIDI output', 'Notes go to a device or another program with their velocity, and no keys are pressed. Playback goes on whatever window is in front.'],
    ['Bridge to QWERTY', 'Your MIDI keyboard presses the keys of your game, chords and releases included. shhh doesn\'t need to be playing.'],
    ['Virtual outputs', 'shhh can appear as a MIDI device to other programs, with the driver that comes with loopMIDI.'],
    ['Velocity', 'From the sheet, constant, random, rising and falling, along a curve you draw, or by how fast the music is.'],
    ['88 keys', 'Sheets from MIDI files play at their real pitch, beyond the 61 keys of a game.'],
    ['Tracks', 'Switch single tracks of a MIDI file off and on without importing it again.'],
    ['Nothing left hanging', 'A device that is unplugged gets every note let go first, and is connected again when it is back.']
  ]],
  ['record', 'Recording', 'Keep what was played, and make a sheet of it.', [
    ['The recorder', 'Records what shhh plays and the keys you play yourself, each with its real start and length.'],
    ['Trim and listen', 'Cut the beginning and end, hear it through Windows\' synthesizer, and give it a name.'],
    ['Sheet or MIDI', 'Save a recording as a sheet with its exact timing, or export it.']
  ]],
  ['look', 'Making it yours', 'shhh starts in Onyx, true black and white. You can change all of it.', [
    ['Themes', 'Onyx, Midnight and White. Change one and it becomes your own.'],
    ['Theme Editor', 'Every color, the roundness of corners and the color of each kind of note, with a preview and a check that text stays readable.'],
    ['Glass and pictures', 'See-through surfaces over a picture or an animated GIF of yours.'],
    ['Sharing', 'A theme is one file, picture included.'],
    ['Layouts', 'Save how the window is arranged and switch between arrangements.'],
    ['Dashboard', 'Choose which sections it shows, and in which order.']
  ]],
  ['daily', 'Every day', 'The small things that decide whether a program is pleasant to use.', [
    ['Command palette', 'Ctrl+K finds every page, sheet, setting and action.'],
    ['Presets', 'Save a combination of mode, speed, pitch and profiles, and apply it with one click.'],
    ['Opens as you left it', 'The windows, the page and the sheet come back, and shhh offers to go on where you stopped.'],
    ['Updates itself', 'New versions are downloaded, checked and installed when you agree. If one doesn\'t start, the old one comes back.'],
    ['Backups', 'One file with everything you made, weekly or daily.'],
    ['Extensions', 'Themes, commands and sheets in a folder. They can\'t run code.'],
    ['Keyboard and screen readers', 'Everything can be reached with Tab, and Narrator reads every control.'],
    ['Built-in guide', 'Searchable, under Help, with everything that is new in each version.']
  ]]
]

const strip = `<figure class="lineup">
${shot('floater-viewer-expanded', 'The Visual Viewer floater with the full note view', { sizes: '460px' })}
${shot('floater-current-sheet', 'The Current sheet floater', { sizes: '380px' })}
${shot('floater-recorder', 'The Recorder floater', { sizes: '340px' })}
${shot('floater-pitch', 'The Transpose and octave floater', { sizes: '280px' })}
</figure>`

const section = ([id, name, text, items, picture]) => `<section id="${id}" aria-labelledby="${id}-name">
<h2 id="${id}-name">${name}</h2><p class="lead">${text}</p>
<dl>${items.map(([what, how]) => `<div><dt>${what}</dt><dd>${how}</dd></div>`).join('')}</dl>
${picture === 'floaters' ? strip : picture ? `<figure class="wide">${shot(picture[0], picture[1], { sizes: '(min-width: 1000px) 72vw, 100vw' })}</figure>` : ''}
</section>`

const count = groups.reduce((sum, group) => sum + group[3].length, 0)

export const page = {
  path: 'features/',
  kind: 'features',
  title: 'Features',
  description: `Everything shhh can do, ${count} features in ${groups.length} groups: playing, timing, transcription, sheets, MIDI, floaters, themes and more.`,
  body: `<div class="page grid head"><h1>Everything it does</h1><p class="lead">${count} features in ${groups.length} groups. Each one is in version ${site.version}, and the <a href="~/docs/">documentation</a> explains how to use it.</p></div>
<div class="page grid all">
<nav class="index" aria-label="Groups of features">${groups.map(([id, name]) => `<a href="#${id}">${name}</a>`).join('')}</nav>
<div class="groups">${groups.map(section).join('')}
<p class="after"><a class="button main" href="~/download/">${icon('download')}Download shhh</a><a class="arrow" href="~/technology/">See how it works inside ${icon('next')}</a></p>
</div></div>`
}
