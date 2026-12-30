# Playback

Everything on this page happens in the **Autoplayer**. The same controls are in the compact window, in the tray menu and in the floaters.

## Automatic, Manual and Natural

| Mode | You | shhh |
| --- | --- | --- |
| **Automatic** | Press Start once | Plays the whole sheet in its own time |
| **Manual** | Press `=` or `-` for every note | Plays the note, chord or run that comes next |
| **Natural** | Play the sheet on your own keyboard or MIDI keyboard | Follows you, marks each note and helps if you ask it to |

You can switch at any time. Each mode has its own [Note Configuration](note-configuration.md), so changing one never changes the others.

### Automatic

Press **Start** and shhh plays the sheet to the end. While **Scheduling** is on, a countdown of 3 seconds runs first. Turn Scheduling off beside the player and playback starts at once.

shhh never types into its own window: when that comes to the front, playback pauses. Choose your game as the [target window](#where-the-notes-go), and it pauses for every other window as well. With **Auto Resume** (Session › Target, on by default) it carries on by itself 0.4 seconds after the game is back in front. A pause of your own is never undone.

With **Hold to play**, notes only play while you hold the pause key.

### Manual

Each press of the trigger key plays the next note. If you hold the key, the note stays down until you let go, like on a real piano.

**Hold to play** in Manual lets you hold `\` to play on through the notes in their own time. You can use it to get past a fast passage and take over again afterwards.

**Play with any keys** (Settings › Playback) lets the keys you already know stand in for the trigger. Press any keys in rhythm and the right notes play.

### Natural

Your keys reach the game untouched, and shhh never plays the sheet for you. It compares what you press with the sheet:

- Right notes turn green and your place moves on.
- Wrong notes turn red. shhh waits for the right one, or moves on if you prefer that.
- Keys pressed within 60 ms of each other count as one chord.
- The trigger key skips a note.

**Note Assist** is off by default. Turned on, it keeps a wrong key from the game and plays the sheet's note in its place, for exactly as long as you hold your key. You find it with all other rules for Natural in Note Configuration › Natural.

## Keys

| Key | Automatic | Manual | Natural |
| --- | --- | --- | --- |
| `F1` | Start and stop | Start and stop | Start and stop |
| `=` `-` | Stop | Play the next note | Skip the note |
| `[` | Left to the game | Strike the last note again | Left to the game |
| `]` | Back one note, and play on | Back one note, and play it | Back one note |
| `\` | Pause and resume | Pause and resume | Pause and resume |
| `'` | Back to the start, and play on | Back to the start | Back to the start |

While a session runs, the trigger and restart keys are not passed on to your game. Turn that off with **Keep hotkeys from the game** in Settings › Keyboard Shortcuts.

## Moving through the sheet

Click or drag the timeline, or click a note in the Partial or Full view. A paused session stays paused.

**Loop section** repeats part of the sheet. Go to the first note and choose **Set start**, go to the last one and choose **Set end**. You can also drag both ends on the timeline or right-click a note.

**Resume at note …** appears when you stopped a sheet halfway. It carries on from that note.

## Speed and pitch

These are in Session › Sound. They apply at once, also while a sheet plays, and never change the sheet itself.

| Setting | Range | What it does |
| --- | --- | --- |
| **Speed** | 25 to 400% | Scales every gap, and the times inside chords and runs |
| **Tempo** | BPM | The same speed as beats per minute (Automatic) |
| **Transpose** | −24 to +24 | Moves every note by semitones |
| **Octave** | −4 to +4 | Moves every note by octaves |
| **Smart Transpose** | Off by default | Moves notes that fall off the keyboard to the nearest octave that has them |

A note that Transpose or Octave pushes past the 61 keys comes back by whole octaves. Turn off **Keep transposed notes in range** in Settings › Playback to leave such notes out instead.

## Configured or Original

**Original** plays the sheet exactly as it is written: a text sheet at an even pace, an imported MIDI file in the timing of the file. This is the default until you choose for yourself. **Configured** adds everything you set in Note Configuration. You can switch while a sheet plays and hear the difference.

## Holding notes, and sustain

**Playback profiles** set how long keys stay down and how often each note is struck. Normal holds a key for 30 ms, Slow for 60 ms and Fast for 20 ms. Choose one in Session › Playing, or make your own in Settings › Playback.

**No Doubles** keeps a key that is still down from being struck again. The note is held on instead.

**Sustain** (Session › Sound, off by default) makes notes ring on after their keys come up.

- **Pedal** follows the pedal in the sheet, on your game's pedal key. Sheets from MIDI files, MuseScore, MusicXML and recordings have one if the file did, and [Smart Humanization](smart-humanization.md) can add one. For a sheet without a pedal, shhh holds the key while the music rings and lifts it for 40 ms when a new chord begins, so chords don't blur. After a silence you can set (4 seconds by default) the pedal comes up.
- **Always** holds the pedal key from the first note to the end.
- **Toggle** is for games where one press of the pedal key turns sustain on and the next press turns it off. It follows the same pedal as Pedal does, but shhh presses the key once each time the pedal goes down or comes up, instead of holding it. Have sustain off in the game when you start. shhh can't see whether it's on, so if it ever ends up the wrong way round, press the key once yourself.

The pedal of a file is kept since version 0.9.2. Import older sheets again to get theirs.

The pedal key is `Space` until you choose another. **Inverted** is for games that sustain unless the key is down. When you switch to another window and come back, shhh presses the key again. Pausing or stopping always lets it go. With Toggle, stop in the game or go back to it within 30 seconds, so shhh can turn sustain off there.

## Where the notes go

Session › Target has two choices.

- **System-wide** sends keys to whatever program is in front, never to shhh itself.
- **Target window** sends keys only to the program you choose. If another window comes in front, playback pauses.

Connect a [MIDI output](midi.md) and the notes go there instead, and no keys are pressed.

## Queue, schedule and presets

- **Queue** (Session › Sheet) plays sheets one after another. Drag them into order. With **Auto** off, shhh waits after each sheet until you press Next.
- **Schedule** starts Automatic playback after 10 seconds, 30 seconds, 1 minute, 5 minutes or any time you set.
- **Presets** (Session › Sheet) keep a combination of mode, speed, pitch, profiles, loop and start delay, and apply all of it at once.

## Key Repeater

Holding a key normally plays once. Turn on the **Key Repeater** in Settings, and in Manual a held trigger key plays on through the sheet or repeats the same note. You set how long to hold before it starts, how fast it repeats and which keys do it.
