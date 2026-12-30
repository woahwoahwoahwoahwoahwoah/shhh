# Audio Reader

The **Audio Reader** listens to a recording and writes down the piano notes it hears. It takes audio files (MP3, WAV, FLAC, M4A, OGG, Opus, WMA and more), the sound of videos (MP4, MOV, MKV, WebM, AVI) and YouTube links, up to two hours long.

Solo piano works best. Dense chords, a lot of pedal, other instruments, voices and echo all cost accuracy, and shhh marks the notes it is unsure of.

## Reading a recording

1. Open **Audio Reader** and drop a file on the page.
2. Choose an engine, see below.
3. Wait while it listens. You can keep using shhh, and **Cancel** stops at once.
4. Check the notes, then press **Load**.

## Reading a YouTube video

1. Copy the link of the video.
2. Paste it into the field under **Choose a recording…** and press **Read**. You can also drag the link onto the page.
3. shhh gets the details of the video, downloads its sound and reads it like any recording. It shows how far each step is, and **Cancel** stops at once.

The sound stays with the reading, so you can play it while you check the notes. It goes when you delete the reading. More about links, and what to do when one doesn't work, is under [YouTube links](transcription.md#youtube-links).

## The two engines

| | Shhh Audio Engine | Legacy |
| --- | --- | --- |
| Accuracy | Much better. The default | Good enough for a quick look |
| Speed | A three-minute piece takes a little over one minute on a small two-core laptop. A faster PC needs less | About ten seconds for the same piece |
| Memory | About 1 GB while it runs | Little |
| Hears | Start, end and force of every note, and the pedal | Start and end of every note, and roughly its force |
| Based on | Transkun by Yujia Yan, a transformer network for piano, built into shhh | Basic Pitch by Spotify |

You can read the same recording again with the other engine. Undo takes you back.

## No file? Listen to this PC

The card beside the file field starts the [Listening floater](listening-floater.md) from this page. It writes down the piano music your PC is playing right now. The card has the same buttons as the floater, so you can start, pause, stop and save without leaving the page.

![The Audio Reader before a recording is chosen: a field for files with a line for YouTube links on the left, and the card Listen to this PC on the right](../screenshots/audio-start.webp)

## Checking the notes

![Forty seconds of Handel's Passacaglia in the Audio Reader: the sound above, and below it the 278 notes that were heard](../screenshots/audio-reader.webp)

The recording and the notes share one timeline: the waveform on top and the notes below it.

- **Play** the recording, the notes, or both together to compare them.
- Solid notes are sure. Amber ones are worth a look, red ones are probably wrong. A click on a note says why, for example that it may only be an overtone of a louder one.
- Behind the notes you see faintly what the engine heard. That helps you find a missed note.
- Drag across the waveform to mark a part and loop it.

Change notes with the mouse or the keyboard, add one with a double-click, and use **Next to check** (`N`) to go from one doubtful note to the next. **Delete doubtful** removes all red notes at once, and Undo brings them back.

## The beat

shhh also looks for the beat, so that bars start where you hear them. If it is wrong, set the tempo or the beats per bar yourself and choose **Analyze again**. The recording is not listened to a second time.

## What becomes of it

**Load** makes a sheet with the timing exactly as played and opens it in the Autoplayer. Notes that start within 30 ms of each other become one chord, because nobody presses all keys at the same instant. Each of them still plays at its own time. **Export** saves a MIDI file with a tempo map.

Recordings you have read stay on the page. shhh keeps the notes and the waveform but doesn't copy your file. If you moved it, **Locate recording…** finds it again. Only the sound of YouTube videos is kept.
