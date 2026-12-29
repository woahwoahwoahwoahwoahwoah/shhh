# Listening floater

The **Listening floater** hears the piano music your PC plays and writes it down as a sheet while it plays. It works with a video in your browser, a music player or a game. The sound stays on your PC.

![The Listening floater hearing a piano: the sound with the notes found in it, and the sheet written so far](../screenshots/listening-floater.webp)

## Using it

1. Open it with **Listen to this PC** in the [Audio Reader](audio-reader.md), from Settings › Visual Viewer › Floaters, from the Control Panel or from the command palette. It is the same floater wherever you open it.
2. Start the music and press **Start listening**.
3. The notes appear within a second after they sound.
4. **Pause** leaves out what plays until you press **Resume**. There is no gap in the sheet.
5. Press **Stop** when the piece is over. shhh finalizes the transcription, and then shows what you can do with it.

The strip at the top shows the sound of the last seconds with the notes that were heard. The line under it says what is going on: *Waiting for sound*, *Hearing sound*, *Hearing a piano* or *No piano in this sound*.

One take can be 30 minutes long.

## After Stop

Two buttons appear once the transcription is completed, not before. You can use one, the other or both.

- **Save to library** makes a sheet of the notes under a name you choose. It keeps the timing, the length and the force of every note.
- **Load in Autoplayer** opens the notes in the Autoplayer without saving them. Nothing plays until you press **Start** there. If you save them afterwards, the Autoplayer carries on with the saved sheet.

Read through the notes first if you like. The speaker button plays them.

## Two engines

While the music plays, a quick engine shows each note at once. The Shhh Audio Engine follows behind it and puts more exact notes in place, so what you see can still change a little. On a fast PC that happens every few seconds, on a small laptop about every 15 seconds.

After **Stop** only the last seconds are left to go over. *Finalizing transcription* shows how far that is. It usually takes a few seconds, up to about 15 on a small laptop. **Skip the check** keeps the notes as they are at that moment.

A processor without AVX2 is too slow for this. There, the Shhh Audio Engine starts after **Stop** and can take longer than the music itself.

The newest notes are a first guess. With the pedal down the quick engine can't hear when a key is let go, so their lengths are only settled when the Shhh Audio Engine has been there.

## Piano Check

The checkbox **Piano Check** beside **Start listening** is on at first. You can switch it at any time, while it listens and afterwards. It applies at once, also to the notes already heard, and no sound is lost.

- **On:** only piano notes are written.
- **Off:** other instruments are written too. Where the Shhh Audio Engine recognizes little, because it knows pianos best, the quick engine's notes are used. Speech and drums then leave wrong notes behind.

The floater keeps your choice until you close it.

## What it writes down

With Piano Check on, only piano notes. shhh looks at how each note behaves. A piano note starts suddenly, holds its pitch and fades away by itself. Speech, singing, organ, strings, wind instruments and drums don't, so they are left out, also when they play together with a piano.

There are limits:

- A guitar, a harp or a music box is struck and fades much like a piano, so its notes can come through.
- A quiet piano inside a full band can be missed.
- So can very quiet notes under much louder ones. They lie in the same frequencies as the overtones of the loud notes.

## Good to know

- shhh listens to the speakers or headphones Windows plays through, and follows when you change them.
- The volume of the video or player hardly matters. shhh also hears it when it is turned down low.
- A note ends when its key is let go, as in the Audio Reader, also when the pedal lets it ring on.
- The number of keys, brackets and transposition are the Audio Reader's settings. So is **Detection**, which finds more notes or only the clear ones.
- Closing the floater with unsaved notes asks first. Starting over drops them.
- With the Legacy engine chosen in the Audio Reader, only the quick engine is used.
