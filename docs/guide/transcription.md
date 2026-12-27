# Transcription

The **Transcribe** pages turn other things into sheets. There is one page for each kind of source.

| You have | Use | What you get |
| --- | --- | --- |
| A MIDI file | [MIDI Importer](#midi-importer) | The exact notes, timing and velocities of the file |
| A MuseScore or MusicXML score | [LibreScore](#librescore) | The score as written, with repeats, ornaments and dynamics |
| Printed music as a PDF | [PDF Transcriber](#pdf-transcriber) | The notes read from the page, to check beside it |
| A recording, or a video with sound | [Audio Reader](audio-reader.md) | The notes heard in it |
| A video of a keyboard lighting up | [Synthesia Video Reader](#synthesia-video-reader) | The notes seen on the keys |
| Music playing on your PC right now | [Listening floater](listening-floater.md) | A sheet written while it plays |

Everything is worked out on your PC. No file is sent anywhere.

A MIDI file or a score gives you exact notes. Everything else has to be recognized, which can go wrong. If you can choose, take the MIDI file first, then a score, then a video of keys, and a recording last.

## Checking and loading

PDF Transcriber, Audio Reader and Video Reader show what they read beside the page, the recording or the video. Notes they are unsure of are marked: amber ones are worth a look, red ones are probably wrong. Select a note to see why it was marked.

Correct, add or delete notes, and undo anything with `Ctrl+Z`. **Check notes** looks at everything a second time, by other evidence than before, and suggests changes. Nothing changes until you accept a suggestion.

**Load** makes the sheet and opens it in the Autoplayer. **Export** saves a MIDI file.

## How many keys

Each page asks how many keys the sheet should use.

| Keys | Range | For |
| --- | --- | --- |
| 49 | C2 to C6 | Small keyboards |
| 61 | C2 to C7 | Piano games. The usual choice |
| 76 | E1 to G7 | Larger MIDI keyboards |
| 88 | A0 to C8 | A whole piano, on a MIDI output |

Notes outside the range move in by octaves, or are left out if you prefer that. Beyond 61 keys, the notes are kept where they were written for a [MIDI output](midi.md#midi-output) and shown on the game's keys as well.

## What goes in brackets

- **Chords in [ ]** (on by default) writes keys that start together as one chord.
- **Quick groups in { }** (off by default) writes keys struck right after each other, such as a rolled chord, as one run.

Both only change how the sheet is written and how many presses it takes in Manual. The timing of every note stays the same.

## MIDI Importer

Drop a `.mid` file on the page. shhh lists its tracks with their notes and range, and marks drums. Choose what you want, and the sheet is shown before it is made.

The timing is kept to the microsecond, with every tempo change. The length and velocity of each key are kept too. Notes that start within 10 ms of each other become a chord, and each of them still plays at its own time.

## LibreScore

![Bach's Goldberg Variations opened in LibreScore, ready to be listened to and saved](../screenshots/librescore.webp)

This page opens MuseScore files (`.mscz`, `.mscx`) from MuseScore 2, 3 and 4, and MusicXML (`.mxl`, `.musicxml`, `.xml`).

- **Instruments**: the piano is chosen when there is one. You can add others or take them instead.
- **Play the repeats** writes out repeat signs, endings, D.C., D.S. and codas in the order they are played.
- Ornaments, grace notes, arpeggios, swing, pauses, dynamics and tempo changes play as they do in MuseScore.

The preview shows and plays the result. **Save to library** keeps the sheet, and **Save and play** loads it as well.

shhh reads the files itself. The page is named after LibreScore, the open source project around MuseScore's files, and has no code from it. To look for a score, use [MuseScore scores](sheet-library.md#musescore-scores) in the Sheet Library.

## PDF Transcriber

![The PDF Transcriber: the original page with the recognized notes marked on it, and the selected note on the right](../screenshots/pdf-transcriber.webp)

Drop a PDF of printed piano music on the page, digital or scanned. The music is recognized by **Audiveris**, an open source program that comes with shhh and runs on your PC.

shhh prepares the pages first. It straightens scans, lifts faint print and removes specks, without changing your file. Afterwards it reads the tempo marks itself with Windows' text recognition, because music recognition often misses them. It also checks every bar against the time signature.

To check the result, you see the page with a box around each note and a timeline below it, with the right hand in blue and the left in violet. Handwritten music is not supported.

## Synthesia Video Reader

Drop a video in which the keys of a piano light up, as in Synthesia. shhh finds the keyboard in the picture and says how sure it is. If something is unclear, such as the octave of a keyboard that is cut off, it asks you to look at the points first. You can move them by hand.

Then it follows each key from lit to dark. If the video has sound, it can listen to that as well and take the best of both: the key and the hand from the picture, the exact moment and the force from the sound.

The keys have to light up. A video of a pianist's hands can't be read.
