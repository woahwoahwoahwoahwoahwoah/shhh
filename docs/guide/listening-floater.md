# Listening floater

The **Listening floater** hears the piano music your PC plays and writes it down as a sheet while it plays. It works with a video in your browser, a music player or a game. The sound stays on your PC.

![The Listening floater hearing a piano: the sound with the notes found in it, and the sheet written so far](../screenshots/listening-floater.webp)

## Using it

1. Open it with **Listen to this PC** in the [Audio Reader](audio-reader.md), from Settings › Visual Viewer › Floaters, from the Control Panel or from the command palette. It is the same floater wherever you open it.
2. Start the music and press **Start listening**.
3. The notes appear about a second after they sound.
4. **Pause** leaves out what plays until you press **Resume**. There is no gap in the sheet.
5. Press **Stop** when the piece is over, and **Save to library** to keep it.

The strip at the top shows the sound of the last seconds with the notes that were heard. The line under it says what is going on: *Waiting for sound*, *Hearing sound*, *Hearing a piano* or *No piano in this sound*.

One take can be 30 minutes long.

## The check after Stop

While the music plays, shhh uses its quick engine. After **Stop**, the Shhh Audio Engine goes over the same sound more carefully and puts its own notes in place. That can take as long as the music itself on a slow PC. On a processor with eight threads or more, it already works along while the music plays.

**Skip the check** keeps the notes as they were heard. You can also save right away.

## What it writes down

Only piano notes. shhh looks at how each note behaves. A piano note starts suddenly, holds its pitch and fades away by itself. Speech, singing, organ, strings, wind instruments and drums don't, so they are left out, also when they play together with a piano.

There are limits:

- A guitar, a harp or a music box is struck and fades much like a piano, so its notes can come through.
- A quiet piano inside a full band can be missed.

## Good to know

- shhh listens to the speakers or headphones Windows plays through, and follows when you change them.
- The number of keys, brackets and transposition are the Audio Reader's settings.
- The speaker button plays the notes, so you can hear them before you save.
- Closing the floater with unsaved notes asks first. Starting over drops the sound that was kept.
- With the Legacy engine chosen in the Audio Reader, there is no check after Stop.
