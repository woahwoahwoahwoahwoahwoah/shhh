# shhh 0.6.0

MIDI, the Sheet Library, a Session box floater and a Help window.

Everything that changed since the last version on GitHub (0.5.0). The same list is in shhh under Help › About shhh › What's New.

## New Features

- MIDI devices: a MIDI input and a MIDI output, chosen, connected and disconnected apart, with their status; a device that's unplugged is let go of and taken back when it returns
- MIDI output: while one is connected, the notes go only there and no keys are pressed, for a game or app that reads MIDI; with none connected, keys are pressed as usual
- Bridge MIDI to QWERTY: your MIDI keyboard presses the QWERTY keys of its notes (C2–C7) in your game, chords and releases included, without starting the Autoplayer; Natural Mode follows it as your playing
- Keep MIDI Playing: with a MIDI output connected, playback goes on whatever window is in front
- Smart Transpose (Session › Sound › Pitch, off by default): notes past the keyboard move by whole octaves into range, in what you see and in what plays, keys and MIDI alike; the sheet itself doesn't change
- Octave marks: a note that sounds in another octave than its key has a small raised mark beside it, +1 or (−1), in every sheet viewer and the Visual Viewer
- Virtual MIDI outputs: a MIDI device of shhh's own, under your name, for other apps to choose (needs loopMIDI's driver, which you install yourself)
- MIDI velocity: From the sheet, Constant, Randomized, Dynamic, your own curve, and Playing speed (faster is louder)
- Velocity for selected notes in the Visual Viewer: one value, or a curve across them; every velocity setting in Note Configuration too
- Simulate Sustain on the MIDI output, with a cutoff, no key to hold
- 88 Keys: MIDI sheets play at their own pitch on the MIDI output — for every sheet from the Session box, or for one sheet in Sheets › Details, saved with it
- How many keys to import (49, 61, 76 or 88) in the MIDI Importer, PDF Transcriber, Audio Reader and Synthesia Video Reader
- MIDI tracks of an imported sheet, each checked or unchecked without importing it again
- F1 starts and stops the Autoplayer from any window, never starting a second session (Settings › Keyboard Shortcuts changes it)
- No Doubles: a key still down isn't struck again
- The Session box as a floater over your game, kept in sync with the Autoplayer's both ways
- The Sheet Library reads the community's public Trello boards: thousands of sheets to search, browse by category or board, preview, star and play — kept on your PC to use offline, and checked for new ones daily
- Add source: add a public Trello board to the Sheet Library by its link, checked first; boards you add can be removed
- MIDI files attached to Sheet Library cards: Import MIDI opens them in the MIDI Importer, with the card's title and credit, and a second import opens the sheet the first one made
- Sheet Library sheets with mistakes: each one underlined in the preview, and Fix in Sheets copies the sheet into yours, with its credit, to correct
- Help › About shhh: About, a built-in guide (How to Use) and What's New, in one window
- Get Started: a short tour the first time shhh opens, to open again from Help
- A check for a newer release when shhh starts (only a check: nothing is downloaded)

## Improvements

- Loading a sheet from the Sheet Library makes it the current sheet everywhere: the Autoplayer, Sheets and the floaters
- The Piano Visualizer widens its keyboard to show notes beyond the game's 61 keys where they sound
- The same sheet on several boards is shown once, with every board it came from
- The PDF Transcriber's velocities follow crescendos, diminuendos and accents, not only dynamics
- Glass stays with the theme it's turned on in
- Hold \ to play is a toggle like shhh's others
- The Audio Reader reads files only: YouTube links are gone

## UI/UX Changes

- The Session box in bordered groups: Playing, Sound, MIDI, Sheet and Target; presets below the queue
- Playing: keys first, then Note Configuration, and the playback profile at the bottom
- The MIDI tab has no output modes and no Advanced MIDI: devices, playback, sustain and tracks, evenly spaced
- The Autoplayer: Resume at note beside Set end; Partial and Full beside the mode; Edit sheet beside Copy; a compact key box with Start / Stop and the trigger
- The Sheet Library: tabs across the whole width, category tabs with their counts, Add source in place of Add pack; no shhh Essentials and no summary box
- The Sheet Library's preview: other boards and versions as small square buttons in a row that scrolls sideways, the one shown outlined; the preview stays within the screen and scrolls as one
- The MIDI Importer: tracks and preview side by side, options compact below, sized to fit the screen
- Octave marks are raised beside their notes, with no box around them
- Glass and the background picture are set in the Theme Editor
- The Session box's Timing is called Note Configuration, like the page it belongs to
- Transcribe is called Load in the Audio Reader, the PDF Transcriber and the Synthesia Video Reader

## Bug Fixes

- Glass no longer stays on after switching to another theme; switching back turns it on again, with no restart
- Partial and Full no longer overlap the Natural configuration button
- The MIDI tab no longer leaves gaps at its bottom and around Velocity
- Help › About shhh opens its window instead of a passing message

## Performance and Stability

- The Sheet Library loads while shhh starts, in the background, from what's kept on your PC: nothing is downloaded again, and a library that can't be read doesn't stop shhh starting
- A library kept by an earlier version is brought up to date from the boards already on your PC, without downloading them again
- Cards that are only a picture are left out of the Sheet Library, and a card's MIDI file is kept once fetched
- Bridged keys and MIDI notes are all let go when playing stops, the device goes or the bridge is turned off: no key is left down
