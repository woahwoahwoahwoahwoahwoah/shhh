<div align="center">
<img width="196" alt="image" src="https://github.com/user-attachments/assets/8ebaeec9-f777-49d5-9de1-7e5e65ef445b" />

# SHHH

**An open-source premium C++ virtual piano autoplayer for Windows and Roblox that plays sheets in your piano game, automatically, or you play yourself with note-assistance. It includes a library of over 30,000 sheets, MIDI-to-key bridging, customizable MIDI velocity and a low-latency playback engine, with 50+ features in all.**


![Version](https://img.shields.io/badge/version-0.7.2-informational)
![Platform](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-blue)
[![Download](https://img.shields.io/badge/download-Windows%2010%20%7C%2011-brightgreen)](https://github.com/woahwoahwoahwoahwoahwoah/shhh/releases/latest)
![Built with](https://img.shields.io/badge/built%20with-C%2B%2B20%20%C2%B7%20Qt%206-41cd52)
![License](https://img.shields.io/badge/license-GNU-green)
> **No injection.** shhh doesn't inject code into, modify, or read the memory of any app or game. It plays by sending ordinary keyboard input, the same way you'd type it.

[Main Features](#main-features) · [Documentation](https://github.com/woahwoahwoahwoahwoahwoah/shhh/blob/main/DOCUMENTATION.md) · [Website](https://woahwoahwoahwoahwoahwoah.github.io/shhh) · [Getting started](#getting-started) · [Building](#building-from-source) · [License](#license)

[![Download shhh virtual piano autoplayer](https://a.fsdn.com/con/app/sf-download-button)](https://sourceforge.net/projects/shhh/files/latest/download)

</div>

---

<p align="center">
<img width="900" alt="image" src="https://github.com/user-attachments/assets/6a8caec1-a60b-4489-aac3-a0bd6b40d873" />
  <br><em>The Dashboard: recent sheets, favorites and quick actions</em>
</p>

| | |
|:---:|:---:|
| <img width="1068" height="605" alt="image" src="https://github.com/user-attachments/assets/212caf72-7fd8-4fba-859a-63cb75a94b09" /><br><em>The Autoplayer</em> | <img width="1077" height="537" alt="image" src="https://github.com/user-attachments/assets/e59a84bc-b892-4738-99fe-27a7c80e6350" /><br><em>The Visual Viewer: every note on a time line</em> |
| <img width="1077" height="537" alt="image" src="https://github.com/user-attachments/assets/6ebfa92f-46bc-493c-b3c0-1ddd81b173c7" /><br><em>The Piano Visualizer, 61 keys</em> | <img width="1077" height="537" alt="image" src="https://github.com/user-attachments/assets/0c6fc041-5606-4577-804a-927292cf65aa" /> <br><em>Note Configuration: how every note is played</em> |
| <img width="1077" height="537" alt="image" src="https://github.com/user-attachments/assets/10d855b9-dee2-418b-91cf-ba50b40dc149" /><br><em>The Audio Reader: a recording into a sheet</em> |<img width="1074" height="604" alt="image" src="https://github.com/user-attachments/assets/60e2ef0c-cf3a-49fc-90df-be74d13bb54f" /><br><em>The Music Sheet Reader: convert any PDF into playable notes</em> |
<p align="center">
<img width="900" alt="image" src="https://github.com/user-attachments/assets/d4e74a13-c44d-4417-a0f4-e5669cc8ac47" />  <br>
</p>

---
## Main Features
>  **shhh is still in early development:** Expect performance issues. Everything works, but you may run into bugs and settings may change between versions. Back up your sheets folder before updating (your sheets are plain files you can copy). If something doesn't work as expected, please [open an issue](../../issues) and say what you did, what you expected and what you were playing.

<table>
<tr>
<td width="50%" valign="top">

### Autoplayer
- A separate high-priority thread then presses each key (or sends each MIDI note) at its exact moment, it can play extreme Black MIDI sheets at high precision on QWERTY and MIDI playbacks
- **Automatic** (the default): press Start and shhh plays the whole sheet, to one window or system-wide. Optional countdown, pause and resume with `\`, and jump to any note.
- **Manual**: each press of the trigger key plays the next note or chord.
- **Natural**: you play on your own keyboard and shhh follows along, marking each note right, wrong, assisted or skipped.
- **Precise timing**: lowest possible latency, notes run on their own high-priority thread with a high-resolution timer.

</td>
<td width="50%" valign="top">

  ### Note Configuration

- Note Configuration allows you to decide how your sheet is played, allowing you to customize your pace, stripping away the robotic accuracy of a MIDI. You can set humanization, delays, chord spread, run spacing, or custom playback profiles via the page.
- **Timing Customization** for delays, variation, chord spread, run spacing and line pauses, so playback sounds played rather than mechanical.
- **Humanization** play like a person, missed notes, tempo drifts, hesitations while still sounding beautiful.
- **Playback profiles** (Normal, Slow, Fast or your own) set how long keys are held and how often each note is struck.

<em>Theres more, See <a href="DOCUMENTATION.md#humanizer">Note Configuration</a>.</em>

</td>
</tr>
<tr>
<td width="50%" valign="top">

### Natural playing help

- **Note Assist** puts wrong keys right: the game gets the sheet's note in place of yours, never both. Customizable strength, intensity & tolerance, Works with MIDI input devices.
- **Matching rules**: Force correct case, Both cases in a chord (`[oO]`), Ignore wrong notes and Either case counts.
- **Visual feedback** on every session, wrong notes in red, mark assisted notes, mark notes you played.
- **Either case counts / Force correct case** Shift or not, what you pressed plays. `e` or `E` count as the same note.

</td>
<td width="50%" valign="top">

### Sheets and library

- **Sheets**: your own collection, with `.mid` files imported as sheets. No need to open folders, everything is saved locally and you can import / export data within shhh.
- **Sheet Library**: Contains over 30,000 QWERTY and MIDI sheets, sheets from the virtual piano community's public Trello boards, with search, categories, favorites and one click to play.
- **Three editing views**: visual (drag notes on a timeline), plain text and interactive text for sheet customization / editing.
- **Categories** Each sheet can be categorized in it's own collection, genre and favorites. 

</td>
</tr>
<tr>
<td width="50%" valign="top">

### Transcribe

- **MIDI Importer** turns `.mid` files into playable sheets, with automatic chord grouping and range folding.
- **PDF Transcriber** reads printed piano music, digital or scanned, into MIDI and a sheet you can check against the page.
- **Audio Reader** turns a recording or a video's soundtrack into notes, using shhh's own native AI engine (most accurate) or the Basic Pitch engine (faster).
- **Video Reader** reads Synthesia-style videos by watching the keys light up, and can listen to the sound as well for better accuracy.

</td>
<td width="50%" valign="top">

### Floating Windows (10)

- Floaters are small windows that stay on top of your game, so you can see or control shhh without switching away from it. You can open several at once, such as Next note, Current sheet, Session (the Autoplayer's settings), Piano, Recorder and Transpose & octave. They are accessible via the control panel and search bar.
- **Visual Viewer Floater**: the notes around the one playing, with playback controls, as a bar, a mini sheet or the full note view. Open as many as you like.
- **Piano Visualizer Floater**: falling or rising notes on a 61-key piano.
- **Sheet Library Floater**: load in a MIDI or QWERTY sheet from shhh's built in library (30k+).

</td>
</tr>
<tr>
<td width="50%" valign="top">

### MIDI input and output

- **MIDI output**: send notes to a MIDI device, or to any game or app that reads MIDI, instead of pressing keys.
- **MIDI input**: connect a MIDI keyboard and play along in Natural mode.
- **Bridge MIDI to QWERTY**: your MIDI keyboard presses the matching keys in your game, chords included.
- **Custom velocity**: choose how hard notes play: from the sheet, constant, randomized, dynamic, by playing speed, or with a curve you draw or start from a preset (Linear, Log, Exp, S-curve), smoothed if you like. You can also set it for selected notes, or turn velocity off so every note plays equally hard.
- **Sustain**: Pedal, Hold or Always, with your game's pedal key (Space by default) or on the MIDI output, and **88 Keys** for a fuller piano sound.
- **Virtual MIDI outputs**: create a MIDI device of shhh's own for other apps to use (needs the loopMIDI driver).

</td>
<td width="50%" valign="top">

### Themes and appearance

- **Themes**: use a built-in theme, or make your own in the Theme Editor with a live preview.
- **Glass**: an optional translucent look, saved with each theme, off by default.
- **Background picture**: put your own image or GIF behind the app.
- **Custom colors**: change the accent, text, surfaces and note colors, along with corner roundness and edge lighting.
- **Fix contrast**: checks that your text is easy to read and adjusts the colors if it isn't.
- **Import & export**: save a sheet and export it, everything is saved locally.

</td>
</tr>
</table>

*Read [Documentation](https://github.com/woahwoahwoahwoahwoahwoah/shhh/blob/main/DOCUMENTATION.md) for a full list of features.*


**SHHH 0.7.2 now comes with it's own on-top compacted window, perfect if you don't want to switch back and forth**

<img width="408" alt="image" src="https://github.com/user-attachments/assets/7efe31f5-f732-45b4-9449-c362c142f9b4" />

---

## Getting started

1. Build / download the latest release zip and extract it anywhere. No installer is needed.
2. Run shhh.
3. Import a sheet or MIDI file from the Sheets tab then press "Load in autoplayer".
4. Press **Start** in the Autoplayer and depending on your mode:

| Key | Automatic | Manual | Natural |
| --- | --- | --- | --- |
| `=` `-` | stop | play the next note | skip the note |
| `\` | pause / resume | pause / resume | pause / resume |
| `]` | previous note | previous note | back one note |
| `'` | restart | restart | restart |

All hot-keys can be changed in Settings > Keyboard Shortcuts.

---

## Building from source

**Requirements:** Windows 10/11, Qt 6 (MinGW 64-bit), CMake and Ninja.

```powershell
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=C:\Qt\6.12.1\mingw_64
cmake --build build
```

The release folder and zip is in  `build\dist\`.

---

## License
```text
GNU GENERAL PUBLIC LICENSE
Version 3, 29 June 2007

Copyright (C) 2007 Free Software Foundation, Inc. <https://fsf.org/>
Everyone is permitted to copy and distribute verbatim copies
of this license document, but changing it is not allowed.

Preamble

The GNU General Public License is a free, copyleft license for
software and other kinds of works.

The licenses for most software and other practical works are designed
to take away your freedom to share and change the works.  By contrast,
the GNU General Public License is intended to guarantee your freedom to
share and change all versions of a program--to make sure it remains free
software for all its users.  We, the Free Software Foundation, use the
GNU General Public License for most of our software; it applies also to
any other work released this way by its authors.  You can apply it to
your programs, too.
```

### Third-party components

The GNU License covers our own code. The release bundles other projects that keep their own licenses. Their license files ship next to them in the release folder:

| Component | Used for | License |
| --- | --- | --- |
| [Qt 6](https://www.qt.io/) | the interface | LGPL-3.0 (linked dynamically) |
| [Audiveris](https://github.com/Audiveris/audiveris) | PDF Transcriber's music recognition, run as a separate program | AGPL-3.0 |
| [Basic Pitch](https://github.com/spotify/basic-pitch) | Audio Reader's note model | Apache-2.0 |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) | running the note model | MIT |

---

<div align="center">
<sub>shhh is an independent project and isn't associated with any game or piano app.</sub>
</div>

