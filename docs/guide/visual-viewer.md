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

![The Piano Visualizer: notes falling onto a piano, each key lit in the color of its note](../screenshots/piano-visualizer.webp)

The **Piano Visualizer** is a page of its own. It shows a keyboard with notes falling onto it, or rising from it as they are played.

- **Start** plays the sheet in your game, as the Autoplayer does. While it plays, **Pause** at the top right only stops the picture. Your game keeps playing, and **Play** shows the music again where it is now.
- When nothing is playing, **Play** plays the sheet only on this piano, not in your game. Tick **Sound** beside it to hear the notes through Windows' own synthesizer.
- **Floater** opens the same piano in a small window over your game.
- When a sheet has notes beyond the 61 keys, the keyboard grows to show them.

### Look

**Look**, beside Pause, has three styles:

| Style | What it is like |
| --- | --- |
| **Matching Colors** | A familiar piano. Each key lights up in the color of its note, with a soft beam of light above it |
| **Night** | Dark keys, slim glowing notes, a bright line where they land and a few small sparks |
| **Letters on Notes** | Every note shows the key to press, so you can read ahead |

![The same moment in all three styles: Matching Colors, Night and Letters on Notes](../screenshots/piano-styles.webp)

Each style keeps its own settings: the notes, the letters, the lights and the keys, which can be **Realistic**, **Flat**, **Glass**, **Neon** or **Minimal**. Changing one style leaves the other two alone, and **Reset to Defaults** only resets the one you are looking at.

The Piano [floater](floaters.md) looks like the page, unless you choose another **Style** in its ⋯ menu.
