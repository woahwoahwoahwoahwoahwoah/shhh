<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/shhh-logo-white.png">
  <img src="docs/shhh-logo-black.png" alt="The shhh logo: a serpent in the shape of an S" width="150">
</picture>

# SHHH

**A feature-rich universal piano autoplayer for Roblox and other piano games on Windows 10/11, written in C++.**<br>
Includes an AI trained on real pianists gives your sheets their pedal, their loud and soft notes and a living sense of time.
Includes a powerful playback engine that plays in Roblox and other piano games
and writes new sheets from MIDI files, scores, recordings and videos.

[![Version 0.9.3](https://img.shields.io/badge/version-0.9.3-111111)](https://github.com/woahwoahwoahwoahwoahwoah/shhh/releases/latest)
[![Windows 10 and 11](https://img.shields.io/badge/Windows-10%20%7C%2011-111111)](#system-requirements)
[![C++20 and Qt 6](https://img.shields.io/badge/C%2B%2B20-Qt%206-111111)](#building-from-source)
[![License GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-111111)](LICENSE)

[**Download**](https://github.com/woahwoahwoahwoahwoahwoah/shhh/releases/latest) · [Website](https://woahwoahwoahwoahwoahwoah.github.io/shhh/) · [Documentation](https://woahwoahwoahwoahwoahwoah.github.io/shhh/docs/) · [Release notes](update.md) · [Report a problem](https://github.com/woahwoahwoahwoahwoahwoah/shhh/issues)

[![Download shhh, a virtual piano autoplayer, from SourceForge](https://a.fsdn.com/con/app/sf-download-button)](https://sourceforge.net/projects/shhh/files/latest/download)

</div>

> [!NOTE]
> **No injection.** shhh doesn't inject code into any app or game, change it or read its memory. It plays by sending ordinary keyboard input, the same way you would type it.

<p align="center">
  <img src="docs/screenshots/autoplayer.webp" alt="The Autoplayer playing Chopin's Waltz in A minor. The sheet is on the left with played notes faded, the Session box with its settings on the right." width="46.4%">
  <img src="https://github.com/user-attachments/assets/d4e74a13-c44d-4417-a0f4-e5669cc8ac47" alt="shhh's floaters over a piano game: the current sheet, the next note and My sheets on the left, two Visual Viewers and the falling notes of the Piano floater on the right." width="51.6%">
  <br><sub>Left, the Autoplayer. Right, shhh's floaters on top of a piano game.</sub>
</p>

## AI Smart Humanization playback

Smart Humanization analyzes MIDI data to generate realistic velocity and sustain pedal timing, simulates a real player by adding timing variations, note articulation, chord rolling, tempo sway, hand drift. 

An AI trained on real performances presses the pedal and gives every note its own velocity for MIDI output.

<img src="docs/screenshots/smart-humanization.webp" alt="The Smart Humanization page with Chopin's Waltz in A minor: the humanized notes over the original ones, with velocity and pedal below, and the settings on the right" width="100%">

| | What it adds | Where you hear it |
| --- | --- | --- |
| **Pedal** | The AI presses and lifts the sustain pedal along with the music, like a pianist's foot | In your game with **Sustain** on, and on a MIDI output |
| **Velocity** | Every key gets a loudness of its own, also inside a chord, so phrases can swell and fade | On a MIDI output. Key presses in a game are always equally loud |
| **Timing** | The music runs ahead and falls behind a little, and notes start and end a few milliseconds off | Everywhere |

- **It learned from real pianists.** The AI is [Machine Pianist](https://github.com/ArthurlotLi/machine_pianist), trained on the MAESTRO dataset, which has the force of every key and every use of the pedal.
- **It runs inside shhh.** Most sheets take about a second. Nothing has to be installed, and no sheet leaves your PC.
- **One switch is enough.** With **Humanize every sheet**, each sheet is humanized as soon as you load it. Pieces that a person really played stay as they are.
- **You stay in charge.** Set how much of each part you want, compare before and after, and go back to the original at any time.

More in the [documentation](docs/guide/smart-humanization.md), and in [how it works](#humanizing-a-sheet).

## Contents

| | |
| --- | --- |
| **Start** | [Human playback](#playback-that-sounds-like-a-pianist) · [What shhh is](#what-shhh-is) · [Features](#features) · [Installation](#installation) · [How to start](#how-to-start) |
| **Use it** | [Playing](#playing) · [Page by page](#the-application-page-by-page) · [Compact window and floaters](#compact-window-floaters-and-sessions) · [Themes](#themes-and-appearance) · [Notation](#notation) · [Shortcuts](#keyboard-shortcuts) · [Settings and files](#settings-and-files) · [Updates](#updates-and-releases) |
| **Get help** | [Troubleshooting](#troubleshooting) · [Questions and answers](#questions-and-answers) · [Known limitations](#known-limitations) |
| **How it works** | [Overview](#the-big-picture) · [Reading a sheet](#reading-a-sheet) · [Timing](#the-timing-plan) · [Playback thread](#the-playback-thread) · [Pressing keys](#pressing-keys) · [Following a player](#following-a-player) · [MIDI](#midi-input-and-output) · [Humanizing](#humanizing-a-sheet) · [Audio to notes](#from-audio-to-notes) · [Notes to a sheet](#from-notes-to-midi-to-a-sheet) · [Listening live](#listening-live) · [Scores and videos](#printed-music-scores-and-videos) · [Updating](#how-shhh-gets-updated) |
| **Build it** | [Building from source](#building-from-source) · [Tests](#tests) · [Project structure](#project-structure) · [Contributing](#contributing) · [License and credits](#license-and-credits) |

## What shhh is

**shhh is an open source virtual piano autoplayer for Windows, written in C++.** It plays sheets in Roblox and other piano games by itself, with the pedal, loudness and timing of a pianist if you like, or helps you play them yourself with Note Assist. It comes with a library of more than 30,000 sheets, a bridge from MIDI keyboards to your game, velocity you can shape and a playback engine with very low latency. In all there are [more than 100 features in 13 groups](https://woahwoahwoahwoahwoahwoah.github.io/shhh/features/), made to be easy to use.

Each key is a note, and players share pieces as plain text, such as `[6p] a [etus] [etus]`. shhh reads these sheets and presses the keys in time, as if you had played them.

It covers the whole way of a piece. You can search for it, write it down from almost any source, and send it to a game or to a MIDI device.

- **The game stays untouched.** shhh sends ordinary keyboard input. It doesn't inject code, change files or read another program's memory.
- Playback, previews, viewers, statistics and exports all use the same plan of times.
- Notes read from a recording or a page are marked when they are doubtful, with the reason.
- Sheets are plain files on your PC. There is no account, no tracking and no paid version.

shhh is written in C++20 with Qt 6. It is an independent project and not associated with Roblox or any other game.

## Features

The website lists [all of them](https://woahwoahwoahwoahwoahwoah.github.io/shhh/features/).

<table>
<tr>
<td colspan="2" valign="top">

**Smart Humanization**

- Plays a sheet the way a pianist would. An AI trained on recordings of real pianists **presses the pedal** and gives **every key its own loudness**, and small changes **loosen the timing**.
- **Humanize every sheet** does it by itself as soon as you load a sheet, and leaves pieces alone that a person really played.
- A picture shows the notes, the loudness and the pedal before and after, on top of each other. The original is always kept.
- It runs on your PC in about a second, with nothing to install. [How it works](#humanizing-a-sheet).

</td>
</tr>
<tr>
<td width="50%" valign="top">

**Autoplayer**

- **Automatic** plays the whole sheet, into one window or system-wide. Pause with `\` and jump to any note.
- **Manual** plays the next note or chord each time you press the trigger key.
- **Natural** follows along while you play on your own keyboard.
- **Precise timing**: notes run on a high-priority thread of their own and are [about half a millisecond late on average](#the-playback-thread).
- **Dense sheets**: Black MIDI plays, with key presses or over MIDI.

</td>
<td width="50%" valign="top">

**Note Configuration**

- **Timing**: delays, variation, chord spread, run spacing and pauses at line ends, so a sheet sounds played and not mechanical.
- **Humanization**: a missed note now and then, hesitations and a tempo that drifts, as much as you like.
- **Playback profiles**: Normal, Slow, Fast or your own, for how long keys are held and how often each note is struck.
- There is more in the [guide to Note Configuration](docs/guide/note-configuration.md).

</td>
</tr>
<tr>
<td width="50%" valign="top">

**Help while you play**

- **Note Assist** when playing in natural mode, it helps put wrong keys right. The game gets the sheet's note in place of yours, never both.
- **Upper and lower case**: let either case count, so `e` and `E` are the same note, or have the wrong case corrected.
- **Chords and wrong notes**: one key can play both cases of a chord such as `[oO]`, and wrong notes can be ignored.
- **Colors** show which notes you played, which were wrong and which were assisted.
- Works with a computer keyboard and a MIDI keyboard.

</td>
<td width="50%" valign="top">

**Sheets and library**

- **Sheet Library**: more than 30,000 text and MIDI sheets from the virtual piano community's public Trello boards, with search, genres and favorites. One click plays a sheet.
- **MuseScore scores**: more than 3,000 openly licensed scores to search and convert.
- **Your own sheets**: import and export them inside shhh, and sort them with tags, favorites and collections. Everything is saved on your PC.
- **Three ways to edit**: visual on a timeline, plain text, or interactive text.

</td>
</tr>
<tr>
<td width="50%" valign="top">

**Transcribe**

- **MIDI Importer** turns `.mid` files into sheets, with chords grouped and notes moved into range.
- **LibreScore** reads MuseScore and MusicXML files, and MuseScore links.
- **PDF Transcriber** reads printed piano music, digital or scanned, to check beside the page.
- **Audio Reader** turns recordings and the sound of videos into notes, with shhh's own audio engine (most accurate) or Basic Pitch (faster).
- **Synthesia Video Reader** watches the keys light up, and listens to the sound as well.
- Both also take **YouTube links**.

</td>
<td width="50%" valign="top">

**Eleven floaters**

- Small windows that stay on top of your game, so you can see and control shhh without leaving it. Open as many as you like from the Control Panel or with `Ctrl+K`.
- **Visual Viewer**: the notes around the one playing, as a bar, a mini sheet or the full note view.
- **Piano**: notes falling onto a 61-key piano, in one of three styles.
- **Sheet Library**: find and load a sheet over your game.
- **Listening**: writes down the piano music your PC is playing, and opens it in the Autoplayer.
- [All of them](#compact-window-floaters-and-sessions)

</td>
</tr>
<tr>
<td width="50%" valign="top">

**MIDI**

- **Output**: send notes to a MIDI device, or to a game or program that reads MIDI, in place of key presses.
- **Input**: connect a MIDI keyboard and play along in Natural mode.
- **Bridge MIDI to QWERTY**: your MIDI keyboard presses the matching keys in your game, chords included.
- **Velocity**: from the sheet, constant, random, dynamic, by playing speed or with a curve you draw. Set it for single notes, or turn it off so every note plays equally hard.
- **Sustain** (Pedal, Always or Toggle) with your game's pedal key or on the MIDI output, and **88 Keys** for the full range.
- **Virtual outputs**: a MIDI device of shhh's own for other programs. Needs the loopMIDI driver.

</td>
<td width="50%" valign="top">

**Look**

- **Themes**: three built-in ones, or your own from the Theme Editor with a live preview.
- **Colors and shapes**: accent, text, surfaces and notes, how round corners are and the light along edges.
- **Glass and pictures**: an optional see-through look over an image or GIF of yours.
- **Fix contrast** finds text that is hard to read and corrects it.
- **Share a theme** as a single file, with its picture inside.

</td>
</tr>
</table>

## Installation

### System requirements

| | |
| --- | --- |
| Windows | 10 or 11, 64-bit |
| Disk space | About 700 MB, plus your sheets and recordings |
| Memory | The Shhh Audio Engine uses about 1 GB while it reads a recording. Playing needs far less |
| Processor | 64-bit. Reading audio is faster with AVX2 |
| Internet | Only for the Sheet Library, the score search, links you paste and updates |
| Optional | [Microsoft Visual C++ Redistributable (x64)](https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist) for the Legacy audio engine and the Listening floater. Most PCs have it |
| Optional | [loopMIDI](https://www.tobias-erichsen.de/software/loopmidi.html) to create virtual MIDI devices |

### Setting it up

1. Download `shhh-0.9.3-windows-x64.zip` from the [latest release](https://github.com/woahwoahwoahwoahwoahwoah/shhh/releases/latest) or [on SourceForge](https://sourceforge.net/projects/shhh/files/latest/download).
2. Unpack it into a folder of your own, for example in Documents.
3. Start `shhh.exe`.

The program isn't signed with a paid certificate, so Windows may show a warning. If you downloaded it from the link above, choose **More info** and **Run anyway**. Make sure you have the original file:

```powershell
Get-FileHash .\shhh-0.9.3-windows-x64.zip
```

When it first starts, it reads the public sheet boards of the community. That takes a few minutes and happens once.

**Removing shhh** means deleting its folder. Delete `%LOCALAPPDATA%\shhh` as well if you don't want to keep your sheets.

## How to start

1. Import a MIDI or open the **Sheet Library**, search for a piece then press **Play**.
2. Press **Start** in the **Autoplayer**.
3. Click into your game.

To play a QWERTY sheet from a website, press **Edit sheet** and paste it.

| Key | What it does, also while the game is in front |
| --- | --- |
| `F1` | Starts and stops the Autoplayer |
| `\` | Pauses and resumes |
| `=` `-` | Manual: plays the next note. Automatic: stops |
| `]` | Goes back one note |
| `'` | Goes back to the first note |

## Playing

### Three modes

| | You | shhh | Good for |
| --- | --- | --- | --- |
| **Automatic** | Press Start | Plays the whole sheet in its own time | Listening, performing, background music |
| **Manual** | Press `=` for every note | Plays the note, chord or run that comes next | Playing with your own rhythm |
| **Natural** | Play the sheet on your keyboard or MIDI keyboard | Follows you, marks each note and helps if you like | Learning, and playing for real |

**KEEP IN MIND:** Each mode has its own Note Configuration. You can switch while a sheet is loaded without losing your place.

**Automatic** counts down first, unless you turn Scheduling off. Choose your game under Session > Target, and playback pauses when another window comes in front. With **Auto Resume** it carries on 0.4 seconds after the game is back.

**Manual** holds a note for as long as you hold the key. With **Hold to play** you can hold `\` to let the notes run on in their own time. **Play with any keys** lets you press whatever you like in rhythm, and the right notes come out.

**Natural** compares what you press with the sheet. Right notes turn green, wrong ones red. **Note Assist** can keep a wrong key from the game and play the sheet's note in its place, for exactly as long as you hold your key.

### Shaping the sound

| What | Where | What it does |
| --- | --- | --- |
| Speed, tempo | Session › Sound | 25 to 400%, at once and also in the middle of a sheet |
| Transpose, octave | Session › Sound | Moves every note. Notes that fall off the keyboard come back by whole octaves |
| Smart Humanization | Its own page, or Session › Playing | An AI pianist adds pedal and velocity, and the timing gets small random changes |
| Sustain | Session › Sound | Plays the pedal in the sheet on the game's pedal key, or one that fits the music. It can also hold the key all the way through, or switch sustain on and off in games that work that way |
| Original or Configured | Session › Playing | The sheet as written, or with your Note Configuration |
| Playback profile | Session › Playing | How long keys stay down and how often each is struck: Normal 30 ms, Slow 60 ms, Fast 20 ms, or your own |
| No Doubles | Session › Playing | A key that is still down is held on instead of being struck again |
| Velocity | Session › MIDI | How hard notes play on a MIDI output |

### Loops, queue and presets

Loop a few bars or the whole sheet, line up sheets in the **queue**, start a performance at a set time with **Schedule**, and keep a combination of settings as a **preset**. shhh remembers where you stopped a sheet and offers to go on from there.

## The application, page by page

### Dashboard

The loaded sheet, what you opened last, your favorites and quick actions. You choose which sections it shows and in which order.

### Autoplayer

The name of the sheet is at the top, the sheet in the middle, and the timeline with Start, Pause and Stop stays at the bottom. **Partial** shows the next notes in one row, with the next one large if you like. **Full** shows the whole sheet. The **Session** box, beside the sheet or below it, has five tabs: Playing, Sound, MIDI, Sheet and Target. Click any note to go on from there.

### Visual Viewer

<img src="docs/screenshots/visual-viewer-edit.webp" alt="The Visual Viewer while editing: four selected notes, a waveform of the whole piece above and the note panel on the right" width="100%">

Every note on a timeline, with the whole piece as a waveform above it. In **Edit** you drag notes in time and pitch, change their length, combine them into chords and give single notes their own delay, speed, velocity or number of strikes. The panel explains step by step why a note plays when it does. Sections, bookmarks, saved loops and a summary of the sheet are here as well.

### Piano Visualizer

<img src="docs/screenshots/piano-visualizer.webp" alt="The Piano Visualizer: notes falling onto a piano, each key lit in the color of its note" width="100%">

Notes fall onto a piano or rise from it, in one of three styles: **Matching Colors**, **Night** and **Letters on Notes**, where every note shows the key to press. Each style keeps its own colors, lights, letters and keys. **Play** plays a sheet only on this piano, without pressing keys.

### Note Configuration

<img src="docs/screenshots/note-configuration.webp" alt="The Note Configuration page with the Automatic settings" width="100%">

Where a sheet stops sounding like a machine. Set the gaps between notes, how chords and runs spread, how much varies, curves and rules, and small mistakes if you want them. Profiles hold all of it, and a preview shows the first notes before and after. See the [documentation](docs/guide/note-configuration.md).

### Smart Humanization

The page in the [picture above](#playback-that-sounds-like-a-pianist). It makes the loaded sheet sound as if a person played it. **Pedal** and **Velocity** come from an AI pianist, **MIDI Randomization** lets the music drift and moves the start and the length of notes a little. Each part has its own switch, and **Basic**, **Advanced** and **Expert** decide how many settings you see. **Back to the original** undoes all of it. Turn on **Humanize every sheet** and each sheet is humanized as soon as you load it. Save your settings as a config to load them again later. See the [documentation](docs/guide/smart-humanization.md).

### Sheet Library

<img src="docs/screenshots/sheet-library.webp" alt="The Sheet Library with a search for Chopin" width="100%">

- **Community sheets**: more than 30,000 sheets from over 200 public Trello boards of the virtual piano community. shhh reads them once, keeps them on your PC and then only looks for changes. You can add boards of your own.
- **MuseScore scores**: more than 3,000 openly licensed scores from five collections (MuseTrainer, Distant Listening Corpus, ASAP, OpenScore Lieder and OpenScore String Quartets). Click one, and shhh turns it into a sheet. **Search musescore.com** opens a search there in your browser.

### Sheets and Collections

Your own library, with search, tags, favorites, collections and every earlier version of each sheet. Edit a sheet in three ways: **Visual** on a timeline, **Text**, or **Interactive text**, where notes can be dragged. Import `.txt`, `.json` and MIDI files, or drop text from a website and shhh finds the sheet in it.

### Transcribe

| Page | Reads | How exact it is |
| --- | --- | --- |
| **MIDI Importer** | `.mid`, `.midi` | Exact: every note, length, velocity and tempo change |
| **LibreScore** | MuseScore 2, 3 and 4 (`.mscz`, `.mscx`), MusicXML (`.mxl`, `.musicxml`, `.xml`) | Exact, with repeats, ornaments, swing and dynamics played out |
| **PDF Transcriber** | Printed piano music, digital or scanned | Recognized, to check beside the page |
| **Audio Reader** | MP3, WAV, FLAC, M4A, OGG, Opus, WMA and more, the sound of videos, and YouTube links | Heard, to check beside the recording |
| **Synthesia Video Reader** | Videos of a keyboard that lights up, as files or YouTube links | Seen and heard, to check beside the video |

**MuseScore links.** Paste a link into **LibreScore** and choose **Import**. shhh reads an available score with the LibreScore CLI from [NicolasBonnin's fork](https://github.com/NicolasBonnin/dl-librescore), which is part of the Windows release. It needs a browser for that, so shhh asks for your permission first. The notes open in the preview, and nothing is added to your sheets until you save.

**YouTube links.** Paste one into the **Audio Reader** or the **Synthesia Video Reader**. shhh downloads the sound of the video, or the video itself, and reads it like a file. No browser opens, and nothing has to be installed. Use it for videos you are allowed to download: your own, ones with an open license, or ones whose owner agreed. The [guide](docs/guide/transcription.md#youtube-links) has the details.

<img src="docs/screenshots/audio-reader.webp" alt="The Audio Reader with forty seconds of Handel's Passacaglia: the waveform above and the 278 notes it found below" width="100%">

What is recognized is never taken for certain. Doubtful notes are marked in amber or red, a click says why, and **Check notes** looks at everything a second time by other evidence. **Load** makes a sheet of the result.

The Audio Reader also has a card called **Listen to this PC**. It starts the [Listening floater](#listening-live), which writes down the piano music that is playing right now.

### Playback History and Statistics

Every session with its sheet, length and settings, and what they add up to. Statistics also analyzes the loaded sheet: the usual gap between notes, busy and quiet passages, repeated phrases, and how evenly you played it yourself in Manual.

### Settings

Eleven categories, from the tray icon to extensions. Everything is explained where it is set, and `Ctrl+K` finds each setting by name.

## Compact window, floaters and sessions

<img align="right" src="docs/screenshots/compact-play.webp" alt="The compact window with the player, its notes and the playback settings" width="300">

**The compact window** (`Ctrl+Shift+M`) is all of shhh in the width of a phone. It has the player, Smart Humanization, the Sheet Library, Note Configuration, the Audio Reader with YouTube links, and the most important settings. It stays on top of your game and never takes the keyboard. Change a setting in the middle of a song, and the next key you press still goes to the game.

**Floaters** are small windows that show or control one thing each. There are eleven kinds, and you can open as many as you like:

| Floater | Shows |
| --- | --- |
| Visual Viewer | The sheet with playback controls, as a bar, a mini sheet or the full note view |
| Next note | What plays next, and what follows |
| Current sheet | The sheet as text, to read, loop or edit |
| Session | The Session box |
| Piano | Falling notes on a keyboard |
| Listening | The piano music your PC plays, written down live |
| Recorder | Records what shhh and you play |
| Transpose & octave | Both values, to change in place |
| Sheet Library, My sheets, Collections | Search and load a sheet over the game |

`Ctrl+Alt+H` hides them all and brings them back, also while the game is in front. Each can be hidden from recordings and streams while you still see it.

**Sessions.** shhh opens as you left it, with its windows, floaters, page and sheet. **Layouts** save how everything is arranged, and you switch between them from the top bar. With **Settings per sheet**, every sheet brings its own speed, pitch, mode and profiles.

<br clear="right">

## Themes and appearance

| Onyx, the default | Midnight | White |
| --- | --- | --- |
| <img src="docs/screenshots/autoplayer-onyx-small.webp" alt="shhh in Onyx"> | <img src="docs/screenshots/autoplayer-midnight-small.webp" alt="shhh in Midnight"> | <img src="docs/screenshots/autoplayer-white-small.webp" alt="shhh in White"> |

The **Theme Editor** changes every color, the roundness of corners and the colors of notes, chords and runs. A readability check warns about text that is hard to read and can fix it. **Glass** lays see-through surfaces over a picture or an animated GIF of yours. A theme is a single `.shhhtheme` file, with its picture inside, so it is easy to share. The format is described in the [documentation](docs/guide/themes.md#sharing-a-theme).

**Reduce motion** turns animations off. All controls can be used with the keyboard, and screen readers such as Narrator read their names and values.

## How it works

This part describes what happens inside. It is written from the source code, and the file names tell you where to read on. The [technology pages](https://woahwoahwoahwoahwoahwoah.github.io/shhh/technology/) of the website show the same with figures drawn from real data.

### The big picture

```mermaid
flowchart LR
    subgraph Sources
        T[Text sheet]
        M[MIDI file]
        S[MuseScore, MusicXML]
        P[PDF]
        A[Recording, PC sound]
        V[Video of keys]
    end
    M --> I[MIDI import]
    S --> R[Score reader] --> I
    P --> O[Audiveris] --> R2[Score with doubts] --> I
    A --> E[Audio engines] --> N[Notes with doubts] --> I
    V --> K[Key tracking] --> N
    T --> D[Sheet: notation and timing]
    I --> D
    D --> L[Timing plan]
    L --> B[Playback thread]
    L --> W[Viewers, preview, statistics, export]
    B --> G[Key presses for the game]
    B --> X[MIDI output]
```

Everything meets in the **sheet**. It is a line of notation that people can read, and beside it the exact timing if there is one. A recording, a score and a MIDI file all go through the same MIDI import, so they play, edit and export alike.

### Reading a sheet

`src/core/Notation.cpp`

Sheets come from people, so they contain mistakes. The parser reads the text once from left to right and never stops at one.

- Each of the 61 characters from `1` to `m` becomes a note from C2 (MIDI 36) to C7 (MIDI 96).
- Characters inside `[ ]` become a chord, inside `{ }` a run. A run can contain chords.
- Dashes and bar lines are kept as separators in five strengths, from `-` to `-----`.
- Lines that begin with `#` are skipped.
- Anything else is skipped with a warning. A bracket that never closes is reported with its line and column, and the rest of the sheet still plays.

A sheet from a MIDI file has more to say than its text can hold. shhh therefore stores the start of every note in microseconds, and a length, a velocity and a track for every key, also inside a chord. This timing is tied to the text by a SHA-1 fingerprint. If you edit the text by hand, the fingerprint no longer matches and the old timing isn't used for the wrong notes. The Visual Viewer moves the timing along with its edits.

### The timing plan

`src/core/Timing.cpp`

Before anything plays, shhh works out a **plan**: when each note starts, how long each of its keys stays down, and how the keys of a chord or run are spread. The three modes, the preview, the viewers, the statistics and the MIDI export all read this one plan.

The steps always come in the same order. Each works on the result of the one before.

| | Step | What it does |
| --- | --- | --- |
| 1 | Original timing | From the MIDI file or score. For a text sheet, the base delay plus pauses for dashes, bar lines and line breaks |
| 2 | Tempo and timing curve | A speed for the whole piece, and one that changes along the way |
| 3 | Extra time | Before chords and runs |
| 4 | Rules | "After a bar line, add 80 ms", in the order you put them |
| 5 | Settings of notes | For a group, then for the note itself |
| 6 | Variation | Random, scaled by the intensity |
| 7 | Limits | The shortest and longest gap |
| 8 | Speed | 25 to 400% |

With **Original** instead of Configured, steps 2 to 7 are left out.

Two details matter for long pieces. Variation comes from a fixed seed, so the preview and the performance use the same random values. And what is lost when a time is rounded is carried over to the next note, so a sheet with thousands of notes ends when its MIDI file ends.

### The playback thread

`src/core/PlaybackThread.cpp`, `src/core/AutoplayerEngine.h`

Notes don't wait for the window. They are played by a thread of their own, at the highest priority Windows gives a normal program (`THREAD_PRIORITY_TIME_CRITICAL`). It sleeps on a high-resolution waitable timer until the next job is due. While something plays, shhh also asks Windows not to throttle its process to save power.

```mermaid
sequenceDiagram
    participant W as Window
    participant T as Playback thread
    participant G as Game
    W->>T: Start, with the plan
    loop For each note
        T->>T: Sleep until the note is due
        T->>T: Is the right window in front?
        T->>G: Keys down
        T->>T: Next due time = this due time + gap
        T-->>W: Note played
        T->>G: Keys up, when their length is over
    end
    Note over W: May be busy or frozen. The thread doesn't wait for it.
```

The next note is due a fixed time after the last one **was due**, not after it was played. If one note is 3 ms late, the next one isn't. Only after more than half a second, for example when the PC was asleep, does shhh start to count anew.

The same thread receives your key presses and your MIDI keyboard. A press in Manual is answered right there.

**How late is a note?** The test program plays 1,200 notes and chords, one every 50 ms, and records how late each one was. These are the results on a small laptop with a two-core processor from 2016 (Intel i3-7100U) and Windows 11:

| Condition | Late on average | Latest note |
| --- | --- | --- |
| PC idle | 0.42 ms | 11.6 ms |
| shhh's window frozen, 400 ms at a time | 0.54 ms | 1.2 ms |
| Every core busy | 0.43 ms | 16.9 ms |
| Both at once | 0.54 ms | 11.3 ms |

You can repeat it with the test group `pace`, see [Tests](#tests).

### Pressing keys

`src/core/Input.cpp`

- **Ordinary input.** Keys are sent with `SendInput`, as scan codes. Nothing is injected into the game.
- **The right key on any keyboard.** Each character is looked up in the keyboard layout of the window in front.
- **Shift only where it is needed.** For a black key, Shift goes down, the key goes down, and Shift comes up again. A chord can mix black and white keys. If you hold Shift yourself, it is lifted for white keys and put back.
- **Chords in one piece.** All keys of a chord go to Windows in a single call, so nothing can come between them.
- **No stuck keys.** Each press has a number, and a key is only let go if that press was the latest. When playback pauses, stops, ends or fails, every key comes up. No key stays down for longer than two minutes.
- **Repeated notes.** A key that is still down when it has to play again is let go first. With No Doubles it is held on instead.
- **The right window.** Before every note, shhh checks what is in front. If it's shhh itself, or not the program you chose as the target, playback pauses instead of typing into something else.

**Sustain** holds the game's pedal key along with the music. In **Pedal** mode it follows the pedal in the sheet, which comes from the file it was made of or from Smart Humanization. For a sheet without one, it goes down with a note, comes up for 40 ms when a new chord begins, and is let go after a silence of your choice. **Always** holds it from the first note to the last. **Toggle** follows the same pedal, but presses the key once each time the pedal goes down or comes up, for games where a press turns sustain on or off. If you change windows, the key is let go there and pressed again when you return.

### Following a player

`src/core/NaturalInput.cpp`

In Natural mode, a keyboard hook tells shhh which keys you press. Keys that go down within 60 ms of each other are one attempt, which is compared with the note you are on.

- A complete chord counts at once. Part of one waits for the rest.
- If you play one of the next notes in full, your place moves there.
- shhh recognizes its own key presses by a mark, so it never mistakes them for yours.

With **Note Assist**, a wrong key is held back until the attempt is judged. Then the game gets the right key once, and never yours as well. It stays down as long as your finger does.

### MIDI input and output

`src/core/MidiDevices.cpp`, `src/core/Velocity.cpp`

```mermaid
flowchart LR
    K[MIDI keyboard] -->|note on, off, velocity| T[Playback thread]
    P[Timing plan] -->|due notes| T
    T -->|Bridge to QWERTY| Q[Key presses]
    T -->|Natural mode| N[Matching, Note Assist] --> Q
    T -->|no output connected| Q --> G[Game]
    T -->|output connected| O[MIDI output<br>velocity, sustain, 88 keys] --> S[Synth, music program, game]
```

- **Input** arrives on the playback thread and never takes a detour through the window. With **Bridge MIDI to QWERTY**, each note from C2 to C7 presses its key in the game and lets it go when you do. It works without the Autoplayer.
- **Output** takes the place of key presses. While one is connected, notes go only there, with note-on, velocity and note-off. The pedal of a sheet is sent as controller 64.
- **Velocity** comes from the sheet, or is constant, random, dynamic, drawn as a curve, or worked out from how fast the music is.
- **88 Keys** plays notes from a MIDI file at their real pitch, beyond the 61 keys of a game.
- **Devices** are looked up every two seconds. If one is unplugged, its sounding notes are let go, and it is connected again when it returns.
- **Virtual outputs** make shhh a MIDI device for other programs. Windows can't create those, so shhh uses the driver of loopMIDI if you installed it.

### Humanizing a sheet

`src/core/humanize`

```mermaid
flowchart LR
    S[The sheet's original] --> A[AI pianist] --> V[Velocity]
    A --> P[Pedal]
    S --> R[Drift, starts, durations]
    P -->|moves along| R
    V --> C[Check]
    R --> C --> N[Humanized sheet<br>with its original inside]
```

- **The AI pianist** is [Machine Pianist](https://github.com/ArthurlotLi/machine_pianist), a recurrent network that reads a piece forwards and backwards. It learned from the MAESTRO dataset, recordings of pianists with the force of every key and every use of the pedal. For every key that goes down or up it knows the pitch and the time since the last one, and answers with a velocity and how sure it is that the pedal is down.
- **Same results, less waiting.** shhh has its own code for the network, with AVX2 where the processor has it. The velocities are the same as in the original for every note of the test piece, and the pedal changes at the same moments. It takes about a second instead of ten or more, and Python isn't needed.
- **The random timing** follows [MIDI Humanizer](https://github.com/vincerubinetti/midi-humanizer) step by step: the same seeds give the same numbers, and a smooth curve through random points makes the drift.
- **The order matters.** The AI reads the exact timing first. With 30 ms of random timing before it, its loudness fits that of real pianists clearly worse. The pedal then moves along with the notes.
- **Nothing is lost.** Before the sheet is replaced, shhh checks that no note is missing, out of order or impossible, writes the result and reads it back. If anything is wrong, the sheet stays as it was.
- **Real playing is recognized by its timing.** In a written-out file the same few gaps between notes come back again and again, and the keys of a chord go down together. A person never plays like that, so *Humanize every sheet* leaves such a sheet alone.

### From audio to notes

`src/core/audio`, `src/core/tensor`, `ShhhAudioEngine`

```mermaid
flowchart LR
    F[File] --> D[Decoder<br>Windows or FFmpeg]
    D --> E1[Shhh Audio Engine<br>44.1 kHz, 16 s windows]
    D --> E2[Legacy engine<br>22.05 kHz, 2 s windows]
    E1 --> N[Notes: start, end, force]
    E2 --> A[Activity of 88 keys<br>every 11.6 ms] --> N
    E2 -. second opinion .-> N
    N --> C[Confidence and reasons]
    C --> B[Beat and bars]
    B --> M[MIDI with tempo map]
    M --> S[Sheet]
```

**Decoding.** A recording is read piece by piece, by Windows' own decoders or by FFmpeg for formats Windows doesn't know. It never has to fit into memory as a whole. Up to two hours are read at once.

**The Shhh Audio Engine**, the default, is a transformer network made for piano. It is based on [Transkun](https://github.com/Yujia-Yan/Transkun) by Yujia Yan and reads 16 seconds of sound at a time, with a new window every 14 seconds. Two windows are joined in the middle of the part they share, where both hear well. For every note the engine gives the start, the release and the force, and it hears the pedal. The network runs inside shhh, on routines for matrix arithmetic that were written for it, with AVX2 where the processor has it. There is no Python and no second program.

**The Legacy engine** is [Basic Pitch](https://github.com/spotify/basic-pitch) by Spotify, a small network that ONNX Runtime runs. For every 11.6 ms and each of 88 keys it says how strongly the key sounds and how strongly it starts. shhh makes the notes: one begins where a start is heard clearly, and lasts as long as the key keeps sounding. A faint second start on a key that never stopped counts as the same note.

| | Shhh Audio Engine | Legacy |
| --- | --- | --- |
| Accuracy | Much better | For a quick look |
| Speed | A little over one minute for a three-minute piece on a small two-core laptop, less on a faster PC | About ten seconds for the same piece |
| Memory | About 1 GB | Little |

**Confidence.** Every note gets one, with reasons: the start was faint, the note is very short, or it may only be an overtone of a louder note an octave or a twelfth below. Where the Shhh Audio Engine hesitates, what the Legacy engine heard decides whether the note is kept. Doubtful notes are marked, and shhh asks before they go into a sheet.

### From notes to MIDI to a sheet

`src/core/audio/AudioMidi.cpp`, `src/core/Midi.cpp`

1. **The beat.** The tempo comes from how regularly notes start. Dynamic programming then places each beat where the notes really fall, so the grid can follow a player who speeds up or slows down. Low notes tell whether there are three or four beats to a bar.
2. **The MIDI file.** shhh writes the notes with a tempo map (format 1) and reads the file back once as a test.
3. **The sheet.** The MIDI import turns pitches into keys. Notes that start within 10 ms of each other become a `[chord]`, or within 30 ms in a recording, where fingers never land at the same instant. Each key of a chord keeps its own time. Bars become lines. Notes outside the 61 keys move by whole octaves, and their real pitch is remembered for a MIDI output.

That is the same import that reads any `.mid` file, which is why a transcription behaves like every other sheet.

### Listening live

`src/core/audio/LiveListener.cpp`, `src/core/audio/PianoCheck.cpp`

<img align="right" src="docs/screenshots/listening-floater.webp" alt="The Listening floater while it writes down a piece" width="360">

The Listening floater records what Windows sends to your speakers. Three threads share the work:

- One only collects sound, so nothing is lost when the others are busy.
- One reads new notes every 0.4 seconds with the quick engine. They appear within a second.
- A third follows with the Shhh Audio Engine and puts its more exact notes in place. It looks at the last 16 seconds at a time, in stereo, and rests in between so that your PC stays responsive. After **Stop** only the last seconds are left for it.

The windows of the third overlap by at least two seconds and are joined in the middle of that, where both hear well. Notes the engine is unsure about are weighed with the quick engine's opinion, by the same rule as in the Audio Reader. A note ends when its key is let go, also when the pedal lets it ring on.

A video also has speech, and a song has a band. For each note, shhh goes back to the sound and follows the note's overtones. It measures how much they rise when the note starts, how evenly they fade and how steady their pitch is. A struck string is sudden, fades by itself and holds its pitch. Notes within four seconds of each other vote together, and what sounds like a piano is kept unless its surroundings speak clearly against it.

The `accuracy` tests play known notes to the listener and compare: quiet and loud ones, both ends of the keyboard, fast passages, repeated notes, chords, pedal and long recordings.

**Piano Check** in the floater switches this off. Other instruments are then written too: where the Shhh Audio Engine confirms fewer than half of the quick engine's notes, the quick engine's are used.

It has limits. A guitar, a harp or a music box behaves much like a piano, a quiet piano inside a full band can be missed, and so can very quiet notes under much louder ones.

<br clear="right">

### Printed music, scores and videos

**PDF Transcriber** (`src/core/transcribe`). The music is recognized by [Audiveris](https://github.com/Audiveris/audiveris), an open source program that comes with shhh. shhh prepares the pages, reads the tempo marks itself with Windows' text recognition, and checks every bar against the time signature. If most bars don't fit, it reads the pages again with the time signature covered and keeps the better result. Time is counted in exact fractions of a beat.

**LibreScore** (`MuseScore.cpp`, `MusicXml.cpp`, `Roadmap.cpp`, `Figures.cpp`). shhh has its own readers for MuseScore 2, 3 and 4 and for MusicXML. They find the order in which repeats, endings and codas are played, and turn ornaments, arpeggios, swing, pauses and dynamics into notes. Link imports run the CLI from NicolasBonnin's fork of dl-librescore in a background process and verify the resulting MIDI. `MidiScore.cpp` turns it into measures, hands and instruments for the preview.

**Synthesia Video Reader** (`src/core/video`, `ShhhVideoEngine`). shhh finds the keyboard in the picture, tells from the pattern of black keys which notes they are, and follows each key from lit to dark. If the video has sound, that is read too. Both are shifted until they agree. The key and the hand come from the picture, the exact moment and the force from the sound.

### How shhh gets updated

`src/core/update`

shhh asks GitHub for the latest release. If it is newer, **Update** shows what is new and opens the release in your browser. shhh doesn't install it by itself, because antivirus programs distrust a program that replaces itself, as long as it isn't signed. Versions 0.8.0 to 0.9.2 did. If one of them installs a newer shhh, the new one finishes the job and removes what is left over (`Arrival.cpp`).

The code for installing is still in the project (`Install.cpp`) and tested, but it isn't part of `shhh.exe`. `-DSHHH_SELF_UPDATE=ON` builds it in. A running program can't be overwritten on Windows, but its files can be renamed, and that is how it replaces shhh without a separate installer. Every step is written down before it is taken, so an update that is cut off by a power failure is undone at the next start.

## Notation

Sheets use the usual 61-key layout, from C2 to C7. Uppercase letters and symbols are the black keys.

```text
1!2@34$5%6^78*9(0qQwWeErtTyYuiIoOpPasSdDfgGhHjJklLzZxcCvVbBnm
```

| Text | Meaning |
| --- | --- |
| `t y u` | Notes one after another. Spaces make no difference |
| `[tuo]` | A chord. All keys together |
| `{tuo}` | A run. Quickly one after another, after one press in Manual |
| `-` `--` | A pause, longer with more dashes |
| `\|` | A bar line |
| `# text` | A comment at the start of a line |

This is how *Für Elise* begins:

```text
f D f D f a d s
[6p] 0 e t u p | [3a] 0 W u O a | [6s] 0 e
```

## Keyboard shortcuts

| Shortcut | What it does |
| --- | --- |
| `Ctrl+K` | Command palette: find pages, sheets, settings and actions |
| `Ctrl+1` to `Ctrl+9`, `Ctrl+0` | Open a page, Settings |
| `Ctrl+Shift+M` | Compact window |
| `Ctrl+Alt+H` | Hide or show all floaters, works everywhere |
| `F11` | Focus Mode |
| `Ctrl+N`, `Ctrl+O`, `Ctrl+S` | New sheet, import, save |
| `Ctrl+E` | Edit notes in the Visual Viewer |
| `Ctrl+Z`, `Ctrl+Y` | Undo, redo |
| `Ctrl+G`, `Ctrl+D`, `Ctrl+Q` | Make a chord, duplicate, insert a note |

All of them can be changed, and so can the playback keys, up to three for each action. The [documentation](docs/guide/keyboard-shortcuts.md) has the complete list.

## Settings and files

Everything you make is in `%LOCALAPPDATA%\shhh`:

| | |
| --- | --- |
| `sheets\` | One JSON file for each sheet, with earlier versions |
| `settings.ini` | Settings, keys and playback profiles |
| `humanizer.json`, `delays.json` | Note Configuration and the settings of single notes |
| `themes.json`, `backgrounds\` | Your themes and their pictures |
| `recordings\`, `transcriptions\`, `audio-transcriptions\`, `video-transcriptions\` | What you recorded and transcribed |
| `youtube\` | The sound of YouTube videos you read |
| `sheet-library\`, `score-lists\` | The library, so it works offline |
| `backups\` | A backup each week, unless you change it |

Sheets can live in another folder of your choice. **Extensions** in `extensions\` can add themes, commands and sheets, but can't run code. The [documentation](docs/guide/files-and-extensions.md) describes the format.

## Updates and releases

shhh asks GitHub for a newer release when it starts and every few hours while it runs. You find a check at any time, and the switch to turn this off, in **Settings › Application › Updates**. New versions are downloaded [by hand](docs/guide/updates.md). Why that is so is described [above](#how-shhh-gets-updated).

- Releases: [github.com/woahwoahwoahwoahwoahwoah/shhh/releases](https://github.com/woahwoahwoahwoahwoahwoah/shhh/releases)
- What changed in this version: [update.md](update.md)

Each release is one file named `shhh-<version>-windows-x64.zip`. Inside is one folder with `shhh.exe` and the folder `app`, which has the libraries and engines. `app\release.json` is a list of all files with their size and SHA-256. shhh 0.8.0 to 0.9.2 rely on this name and this list when they update themselves.

## Building from source

You need Windows 10 or 11 and these tools. The Qt installer has all of them.

| Tool | Version |
| --- | --- |
| Qt for MinGW 64-bit, with **Qt Multimedia** | 6.5 or newer. Releases are built with 6.12.1 |
| MinGW 64-bit | The one that belongs to your Qt version |
| CMake | 3.21 or newer |
| Ninja | Any recent version |

```powershell
git clone https://github.com/woahwoahwoahwoahwoahwoah/shhh
```

```powershell
.\build.ps1
```

The script looks for Qt in `C:\Qt` and takes the newest version. Pass `-QtRoot D:\Qt` if yours is somewhere else, and `-Debug` for a debug build. Without the script:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:\Qt\6.12.1\mingw_64
```

```powershell
cmake --build build
```

| Result | Where |
| --- | --- |
| The release zip | `build\dist\shhh-0.9.3-windows-x64.zip` |
| The same files unpacked | `build\dist\shhh-0.9.3\` |
| A copy to work with | `build\shhh.exe` |
| The test program | `build\shhh_tests.exe` |

The engines, their models, Audiveris, LibreScore, yt-dlp and FFmpeg are part of the repository, so nothing else has to be downloaded. A full build takes a while on a small PC. `-DSHHH_RELEASE=OFF` leaves out the release zip and `-DSHHH_BUILD_TESTS=OFF` the tests.

The version number is in one place, the `project` line of `CMakeLists.txt`. The program, its file properties, the zip, the updater and the website all take it from there.

### Dependencies

| Part | Used for | How it is included |
| --- | --- | --- |
| [Qt 6](https://www.qt.io/) (Widgets, Svg, Multimedia) | Windows, drawing, decoding audio | Linked dynamically, files in the release |
| Windows | Input, timers, MIDI, sound capture, text recognition, PDF pages, downloads | System libraries |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) 1.32.0 | Running Basic Pitch | `third_party`, loaded when needed |
| [Basic Pitch](https://github.com/spotify/basic-pitch) 0.4.0 | The Legacy audio engine | Its model in `third_party` |
| [LibreScore CLI, NicolasBonnin's fork](https://github.com/NicolasBonnin/dl-librescore) 0.35.40, commit b51c7a8 | Importing available MuseScore links | `third_party`, runs with the bundled Node.js 22.23.3 runtime |
| [Audiveris](https://github.com/Audiveris/audiveris) 5.11.0 | Reading printed music | `third_party`, runs as a program of its own |
| [yt-dlp](https://github.com/yt-dlp/yt-dlp) 2026.12.12 | Getting videos from YouTube links | Its official Windows build in `third_party`, runs as a program of its own with the same Node.js |
| [FFmpeg](https://ffmpeg.org) 9.1, [gyan.dev](https://www.gyan.dev/ffmpeg/builds/) essentials build | Preparing those videos for the readers | `third_party`, runs as a program of its own |
| Shhh Audio Engine | The main audio engine | `ShhhAudioEngine`, compiled in |
| Shhh Video Engine | Reading keys in videos | `ShhhVideoEngine`, compiled in |
| [Machine Pianist](https://github.com/ArthurlotLi/machine_pianist) | Pedal and velocity in Smart Humanization | Its networks in `third_party`, run by shhh's own code |

There is no package manager and no download during the build.

## Tests

`build\shhh_tests.exe` checks the application from the parser to the windows. It opens windows, moves through them and answers its own questions, so leave the PC alone while it runs. The screen must not be locked.

Running everything takes several minutes. A single group is quicker:

```powershell
$env:SHHH_TEST_ONLY = 'core'; .\build\shhh_tests.exe
```

| Group | Covers |
| --- | --- |
| `core` | Parser, keys, sheets, timing, playback, the main window |
| `midi` | Devices, the bridge, velocity, sustain, the About window |
| `humanize` | Smart Humanization against the results of the two original projects, the pedal from files to playback, the page |
| `natural` | Following a player and Note Assist |
| `features`, `improvements`, `v070`, `compact`, `release` | Features by the version they came with, layouts, tooltips, wording |
| `library`, `scores` | The Sheet Library against a stand-in for Trello, MuseScore and MusicXML |
| `score-cli` | The bundled LibreScore CLI converting a local MuseScore file, followed by verification, library reload and playback checks |
| `score-url-live` | A real MuseScore link submitted through the LibreScore page. Set `SHHH_TEST_SCORE_URL` to test another score you may download |
| `audio`, `listening`, `readers`, `transcribe` | Recordings, live sound, videos and printed music |
| `accuracy` | How many notes the Listening floater and the Audio Reader hear right, miss or make up, measured against known ones. Takes about 15 minutes |
| `youtube` | YouTube links with a stand-in for yt-dlp: refused and cut downloads, cancelling, damaged parts, what is kept and what goes, both pages |
| `updater` | Downloads that break off, wrong checksums, damaged archives, interrupted installations, taking an update back |
| `lag` | Dense sheets with up to 24,000 notes |
| `pace` | How late notes are, as shown [above](#the-playback-thread) |

`updater-live`, `library-live`, `score-url-live` and `youtube-live` need a connection. The other groups run offline.

## Project structure

| Folder | What is in it |
| --- | --- |
| `src/core` | Everything without a window: notation, timing, playback, input, MIDI, sheets, settings, backups |
| `src/core/audio` | Decoders, the audio engines, notes, beat, live listening |
| `src/core/tensor` | Matrix arithmetic for the Shhh Audio Engine, with and without AVX2 |
| `src/core/humanize` | Smart Humanization: the AI pianist, the random timing, the check, the settings |
| `src/core/transcribe` | PDF pages, scores, repeats, ornaments, checks |
| `src/core/video` | Finding a keyboard in a video and following its keys |
| `src/core/library` | Community boards, score collections, watching for downloads |
| `src/core/youtube` | YouTube links: which form of a video is taken, running yt-dlp and FFmpeg, what is kept, a newer yt-dlp |
| `src/core/update` | Looking for updates, and the part that installs them, which is switched off |
| `src/ui` | Windows and pages, themes, icons, floaters, the compact window |
| `ShhhAudioEngine`, `ShhhVideoEngine` | The two engines, with their models |
| `third_party` | Audiveris, LibreScore, yt-dlp, FFmpeg, ONNX Runtime, Basic Pitch and the networks of Machine Pianist |
| `tests` | The test program and its data |
| `cmake`, `resources`, `tools` | Build scripts, file properties, the icon |
| `docs` | The documentation in `docs/guide`, screenshots and the logo |
| `website` | The source of the website. `node website/build.mjs` builds it |

The rule behind it: `src/core` never includes anything from `src/ui`. Windows listen to signals from the core and to a small message bus (`src/core/Bus.h`).

## Troubleshooting

| Problem | What helps |
| --- | --- |
| **No notes play in the game** | Click into the game after you press Start. Check that its piano is open, that Session › Target fits, and that no MIDI output is connected |
| **The game runs as administrator** | Windows doesn't let normal programs send keys to it. Start the game normally, or shhh as administrator too |
| **Notes are missing in fast passages** | Lower the speed, or choose another playback profile. Slow holds keys longer for games that miss quick ones |
| **Black keys come out white** | Try the Slow profile, and don't hold Shift, Ctrl or Alt yourself |
| **A hotkey does nothing** | Another program may use it. Choose a different key in Settings › Keyboard Shortcuts |
| **The Sheet Library is empty** | It needs a connection the first time. Press Refresh. Trello may ask shhh to slow down, so wait a few minutes |
| **The Listening floater hears nothing** | It listens to the device Windows plays through. Check which one that is |
| **Reading a recording takes long** | Close other programs, or use the Legacy engine for a first look |
| **A YouTube link is refused** | Try again a little later, or look for a newer yt-dlp in Settings › Application › Updates |
| **shhh doesn't open** | Unpack the zip completely. Look for its icon beside the clock, because it may already be running |

More in the [troubleshooting guide](docs/guide/troubleshooting.md). If that doesn't help, [open an issue](https://github.com/woahwoahwoahwoahwoahwoah/shhh/issues) with what you did, what you expected and what happened. The version is under Help › About shhh.

## Questions and answers

<details>
<summary><b>Is shhh free?</b></summary>
<br>

Yes, and open source under the GPL-3.0. There is no paid version, no account and no advertising.

</details>

<details>
<summary><b>Can I be banned for using it?</b></summary>
<br>

shhh doesn't change a game, read its memory or inject anything. It sends ordinary key presses. That doesn't mean that every game allows it. Some have rules against automatic input, so read them and decide for yourself.

</details>

<details>
<summary><b>Which games does it work with?</b></summary>
<br>

With games and websites where the computer keyboard plays a piano in the usual 61-key layout, such as the pianos in Roblox. Games that read MIDI work through a MIDI output.

</details>

<details>
<summary><b>Does it send anything about me?</b></summary>
<br>

No. shhh connects to the internet for the public sheet boards and score lists, for files you choose there, for MuseScore and YouTube links you paste, and to ask GitHub for a new version. Recordings, videos, PDFs and sheets stay on your PC.

</details>

<details>
<summary><b>Why does a pasted sheet have no rhythm?</b></summary>
<br>

Because the notation only says which notes follow each other. Play it in Manual with your own rhythm, set pauses in Note Configuration, or look for a MIDI file of the piece.

</details>

<details>
<summary><b>Can it turn a YouTube video into a sheet?</b></summary>
<br>

Yes. Paste its link into the Audio Reader, which reads the sound, or into the Synthesia Video Reader if the video shows keys that light up.

YouTube's terms allow downloads only where YouTube or the owner of the video allows them. So use it for your own videos, for videos with an open license, and where you have permission.

</details>

<details>
<summary><b>Can it play while I use another window?</b></summary>
<br>

Not with key presses, because Windows sends those to the window in front. With a MIDI output it can.

</details>

<details>
<summary><b>How exact are transcriptions?</b></summary>
<br>

MIDI files and scores are read exactly. Recordings, videos and printed pages are recognized, which works best with solo piano, clear pictures and clean print. shhh marks the notes it is unsure of.

</details>

<details>
<summary><b>Do I lose anything when I update?</b></summary>
<br>

No. Sheets, settings and themes are stored outside the program's folder.

</details>

<details>
<summary><b>Does it run on a Mac or on Linux?</b></summary>
<br>

No. Key presses, sound capture, text recognition and MIDI all use Windows.

</details>

## Known limitations

- Key presses only reach the window in front. That is how Windows works.
- A game that runs as administrator can only be played if shhh runs as administrator too.
- The keyboard notation has 61 keys. Notes beyond them are moved by octaves for a game and only keep their pitch on a MIDI output.
- Transcribing recordings is made for piano. Other instruments, voices, a lot of pedal and echo cost accuracy.
- The Listening floater can take a guitar, a harp or a music box for a piano.
- Handwritten sheet music can't be read, and neither can videos of a pianist's hands.
- A MuseScore link needs a browser, and only works if LibreScore can get the score.
- YouTube links depend on YouTube. It can refuse a download, and shhh doesn't sign in, so private videos, videos for members and videos that ask for your age can't be read.
- Virtual MIDI outputs need the driver of loopMIDI.
- The program isn't signed, so Windows may warn you the first time.

## Contributing

Reports, ideas and corrections are welcome in the [issues](https://github.com/woahwoahwoahwoahwoahwoah/shhh/issues). If you want to change the code:

1. Build the project and run the test groups that belong to your change.
2. Keep the style of the files around it. The source has no comments, so names have to say what they mean.
3. Describe in your pull request what changed for the person using it.

The documentation is in `docs/guide`, one Markdown file for each page of the website. Corrections there help as much as code.

## License and credits

shhh is free software under the [GNU General Public License 3.0](LICENSE). You may use, study, share and change it. If you pass on a changed version, it has to stay under the same license, with its source.

The release contains work by others under their own licenses. Their texts are beside the parts they cover.

| Project | Author | License |
| --- | --- | --- |
| [Qt](https://www.qt.io/) | The Qt Company and contributors | LGPL-3.0, linked dynamically |
| [Transkun](https://github.com/Yujia-Yan/Transkun), the model behind the Shhh Audio Engine | Yujia Yan | MIT |
| [Basic Pitch](https://github.com/spotify/basic-pitch) | Spotify | Apache-2.0 |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) | Microsoft | MIT |
| [Audiveris](https://github.com/Audiveris/audiveris) | Hervé Bitteur and contributors | AGPL-3.0, run as a separate program |
| [dl-librescore](https://github.com/NicolasBonnin/dl-librescore), the LibreScore CLI | LibreScore contributors, fork by NicolasBonnin | MIT, run as a separate program |
| [Node.js](https://nodejs.org/) | OpenJS Foundation and contributors | MIT, with further notices in `LICENSE-node.txt` |
| [FFmpeg](https://ffmpeg.org/), through Qt Multimedia | The FFmpeg developers | LGPL-2.1 or later, linked dynamically |
| video2midi, the basis of the Shhh Video Engine | svsd_val | See `ShhhVideoEngine` |
| [JSON for Modern C++](https://github.com/nlohmann/json) | Niels Lohmann | MIT |
| [Machine Pianist](https://github.com/ArthurlotLi/machine_pianist), pedal and velocity in Smart Humanization | ArthurlotLi | Used with the author's permission |
| [MIDI Humanizer](https://github.com/vincerubinetti/midi-humanizer), the random timing in Smart Humanization | vincerubinetti | Used with the author's permission |

The sheets in the Sheet Library belong to the people who arranged them. shhh shows who they are and where a sheet was posted.

<div align="center">
<br>
<sub>shhh is an independent project and isn't associated with Roblox or any other game.</sub>
</div>
