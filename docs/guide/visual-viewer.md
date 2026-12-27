# Visual Viewer

The **Visual Viewer** shows the loaded sheet as notes on a timeline. Time runs from left to right and pitch from bottom to top. It follows playback, and you can edit in it.

![The Visual Viewer with a whole piece as a waveform above and its notes on a timeline below](../screenshots/visual-viewer.webp)

## Reading it

- The **waveform** at the top is the whole sheet. Tall parts are busy ones. Click or drag it to move there.
- Below it are the **notes**. Notes still to come are solid, played ones are outlines, and the one that plays now glows.
- The lane under the notes shows **how long each one waits**. A tall bar is a long wait.
- When the rows are tall enough, each note shows its key.

Zoom with `Ctrl` and the mouse wheel. The button at the top right hides the note panel and leaves all the room to the notes.

## View and Edit

![Editing in the Visual Viewer: four selected notes, and the panel with their settings on the right](../screenshots/visual-viewer-edit.webp)

The page opens in **View**. Nothing about the sheet can change there. Click a note to play from it, or drag the playhead.

Press **Edit** or `Ctrl+E` to change notes:

- Drag notes sideways to move them in time, and up or down to change their pitch.
- Drag the right end of a note to change its length.
- **Add**, **Cut** and **Delete** at the top are tools for the mouse.
- `Ctrl+G` makes a chord of the selected notes. Right-click for more, such as splitting a chord or turning notes into a run.

Select several notes with a frame, with `Ctrl`-click or with `Ctrl+A`. A change then applies to all of them.

## Settings of a note

The panel on the right shows when a note plays, how long it waits and why. The reasons are listed step by step, from the original timing to the final gap.

You can give a note its own delay, length, speed, velocity and number of strikes. Several notes can share a **group**, and you can draw a curve of speed or velocity across them. These settings belong to the sheet and to the mode you are in, so Manual and Automatic can differ.

## Sections, bookmarks and loops

Mark a passage as a **section** such as Intro, Verse or Chorus. Sections have their own color, and each can use another Note Configuration profile. **Bookmarks** take you back to a place. **Saved loops** repeat a passage as often as you say, or without end.

## Diagnostics

The panel also has a summary of the sheet: its range, how many chords and runs it has, the usual gap, the busiest moment and phrases that repeat.

## Piano Visualizer

![The Piano Visualizer: notes falling onto a labeled keyboard, with the sounding keys lit](../screenshots/piano-visualizer.webp)

The **Piano Visualizer** is a page of its own. It shows a keyboard with notes falling onto it, or rising from it as they are played.

- **Preview** plays the sheet only here, at the tempo you set and without pressing any keys. **Sound** lets you hear it through Windows' own synthesizer.
- The keys can look **Realistic**, **Flat**, **Glass**, **Neon** or **Minimal**. Colors, glow, speed and labels can be changed as well.
- When a sheet has notes beyond the 61 keys, the keyboard grows to show them.

The same piano is available as a [floater](floaters.md) over your game.
