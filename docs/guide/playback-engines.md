# Playback engines

This page explains what happens between the text of a sheet and the keys in your game. You don't need it to use shhh, but it helps when you want to change how a piece sounds. The [technology pages](https://woahwoahwoahwoahwoahwoah.github.io/shhh/technology/) go deeper and show diagrams.

## From a sheet to a plan

When you load a sheet, shhh reads it once, note by note. Anything it can't read is reported with its line and column, and the rest still plays.

Then it works out a **plan**: for every note, when it starts, how long it stays down and how the keys of a chord or run spread out. The three modes, the preview on the Note Configuration page, the Visual Viewer and the MIDI export all use this one plan. What you see is what plays.

The steps are always taken in this order, and each one works on the result of the one before.

1. **The original timing.** An imported MIDI file brings its own, down to the microsecond. For a text sheet it is the base delay plus the pauses for dashes, bar lines and line breaks.
2. **Tempo**, and then the **timing curve**.
3. **Extra time** before chords and runs.
4. **Rules**, in the order you put them.
5. **Settings of a group, then of the note itself.**
6. **Variation**, scaled by the intensity. Notes you timed exactly are left alone.
7. **The shortest and longest gap** allowed.
8. **Speed.**

With **Original**, steps 2 to 7 are left out.

Variation is random but repeatable. The same seed is used for the preview and for playing, so you hear exactly what you saw. **New variation** draws another one.

The timing of a MIDI file belongs to the exact notes it was made for. If you edit the notation of such a sheet, the old timing would no longer fit, so shhh drops it and times the sheet like any text sheet.

## The playback thread

Notes are not played by the window. A thread of their own does that, at the highest priority Windows gives to normal programs, and it waits on a high-resolution timer. A busy window or an open menu doesn't hold it up.

Each note is due a fixed time after the one before **was due**, not after it was played. A note that comes 2 ms late therefore doesn't push back the rest of the sheet. Only after more than half a second, for example when the PC was asleep, does shhh start counting anew.

Before every note, shhh looks at which window is in front. If it's shhh itself, or not the program you chose as the target window, playback pauses instead of typing into something else.

## Which engine does what

| Part | Used by | What it decides |
| --- | --- | --- |
| Automatic | Automatic, Hold to play | Plays the plan from note to note |
| Manual | Manual, Play with any keys | Plays the next note the moment your key goes down |
| Natural | Natural | Compares your keys with the sheet, and corrects them if Note Assist is on |
| Key output | Every mode | Presses and releases keys in the game |
| MIDI output | Every mode, while an output is connected | Sends note-on, velocity and note-off, and presses no keys |
| Pedal | Sustain | Holds the pedal key, or sustains on the MIDI output |

Your key presses in Manual are handled on the same thread the moment Windows reports them. They don't wait for the window.

## How keys are pressed

shhh sends ordinary keyboard input, the same kind a keyboard sends. It looks up each key in the keyboard layout of the game's window and holds Shift only for the keys that need it. Nothing is injected into the game, and its memory is not read.

A key that is still down when it has to play again is let go first and then struck. Every key shhh pressed is let go when playback pauses, stops, ends or fails, and no key is held for longer than two minutes.

## The transcription engines

Reading a recording, a page or a video is separate from playing. [Transcription](transcription.md) gives an overview, and [Audio Reader](audio-reader.md) explains the two audio engines.
