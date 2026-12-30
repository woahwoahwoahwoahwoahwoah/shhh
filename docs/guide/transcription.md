# Transcription

The **Transcribe** pages turn other things into sheets. There is one page for each kind of source.

| You have | Use | What you get |
| --- | --- | --- |
| A MIDI file | [MIDI Importer](#midi-importer) | The exact notes, timing and velocities of the file |
| A MuseScore or MusicXML score | [LibreScore](#librescore) | The score as written, with repeats, ornaments and dynamics |
| Printed music as a PDF | [PDF Transcriber](#pdf-transcriber) | The notes read from the page, to check beside it |
| A recording, or a video with sound | [Audio Reader](audio-reader.md) | The notes heard in it |
| A video of a keyboard lighting up | [Synthesia Video Reader](#synthesia-video-reader) | The notes seen on the keys |
| A YouTube link | Audio Reader or Synthesia Video Reader, see [YouTube links](#youtube-links) | The notes heard or seen in the video |
| Music playing on your PC right now | [Listening floater](listening-floater.md) | A sheet written while it plays |

Everything is worked out on your PC. None of your files are sent anywhere.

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

### Import a MuseScore link

Paste a score link such as `https://musescore.com/user/123/scores/456` into **LibreScore**, then select **Import** or press Enter. Use a score you have permission to download. The page also accepts `/username/scores/456` and `/score/456` links on musescore.com. It removes sharing parameters and fragments.

The Windows release includes [NicolasBonnin's fork of dl-librescore](https://github.com/NicolasBonnin/dl-librescore) 0.35.40 and a private Node.js runtime. Both are in the `app` folder beside `shhh.exe`. There is no separate installation. The page shows progress and lets you cancel. If LibreScore cannot access a score, check the link or choose a MuseScore file you already have.

The CLI supports MIDI, MP3 and PDF downloads from URLs. shhh runs the package's CLI with `--input <score URL> --type midi --output <temporary folder>` because MIDI carries the notes and timing. Other formats such as MSCZ and MusicXML are conversion options for local inputs. You do not need to supply a MIDI file.

LibreScore needs a browser to read a score from its link, so shhh asks for your permission before every import and you see the window open. If you don't allow it, shhh tells you that it couldn't read the sheet and nothing is imported. Local files and scores from the Library never need a browser, so there is no question for them.

shhh checks the output for playable notes and opens it in the same preview as a local score. Look at the notes, listen to them, choose the instruments and settings, then select **Save to library** or **Save and play**. Nothing is added to your sheets before that. **Play the repeats** is missing here because the MIDI file has no repeat signs to follow.

A saved sheet keeps the source URL, the filename supplied by LibreScore, track information and available credits. The original file goes to `%LOCALAPPDATA%\shhh\scores`. Some downloads lack composer information. Importing the same score number again finds the existing sheet.

### Open a local score

For local files, drop a score here or select **Choose a file** to preview it and change the conversion settings.

- **Instruments**: the piano is chosen when there is one. You can add others or take them instead.
- **Play the repeats** writes out repeat signs, endings, D.C., D.S. and codas in the order they are played.
- Ornaments, grace notes, arpeggios, swing, pauses, dynamics and tempo changes play as they do in MuseScore.

The preview shows and plays the result. **Save to library** keeps the sheet, and **Save and play** loads it as well.

shhh reads local score files itself, without Node.js or the CLI. To look for a score, use [MuseScore scores](sheet-library.md#musescore-scores) in the Sheet Library.

## PDF Transcriber

![The PDF Transcriber: the original page with the recognized notes marked on it, and the selected note on the right](../screenshots/pdf-transcriber.webp)

Drop a PDF of printed piano music on the page, digital or scanned. The music is recognized by **Audiveris**, an open source program that comes with shhh and runs on your PC.

shhh prepares the pages first. It straightens scans, lifts faint print and removes specks, without changing your file. Afterwards it reads the tempo marks itself with Windows' text recognition, because music recognition often misses them. It also checks every bar against the time signature.

To check the result, you see the page with a box around each note and a timeline below it, with the right hand in blue and the left in violet. Handwritten music is not supported.

## Synthesia Video Reader

Drop a video in which the keys of a piano light up, as in Synthesia, or paste its [YouTube link](#youtube-links). shhh finds the keyboard in the picture and says how sure it is. If something is unclear, such as the octave of a keyboard that is cut off, it asks you to look at the points first. You can move them by hand.

Then it follows each key from lit to dark. If the video has sound, it can listen to that as well and take the best of both: the key and the hand from the picture, the exact moment and the force from the sound.

The keys have to light up. A video of a pianist's hands can't be read.

## YouTube links

The Audio Reader and the Synthesia Video Reader have a field for YouTube links. Paste the link of a video, and shhh downloads what it needs and goes on as with a file. No browser opens, and you don't have to install anything.

| | Audio Reader | Synthesia Video Reader |
| --- | --- | --- |
| What it downloads | The sound, about 1 MB a minute | The picture with 720 lines, at 60 pictures a second if YouTube has them, and the sound |
| What happens next | It listens for the notes | It finds the keyboard. You check it, then press **Read the notes** |
| What stays | The sound, until you delete the reading | The sound. The video goes when you close the reading, and **Get the video again** brings it back |

![A video from YouTube in the Synthesia Video Reader: the lit keys in the picture, and below it the 548 notes that were read](../screenshots/youtube-video.webp)

*The video is [J. S. Bach, Sinfonia 4](https://www.youtube.com/watch?v=z4U1Dw4hW9s) by Pianow, licensed CC BY.*

More lines than 720 don't help. In tests, shhh read the same notes at every size. More pictures a second make the start of each note more exact.

Links to `youtube.com/watch`, `youtu.be`, Shorts and past live streams work, for videos up to two hours long. For a playlist, open one of its videos and copy that link.

**Which videos you may use.** YouTube's terms allow downloads only where YouTube or the owner of the video allows them. Use links to your own videos, to videos with an open license (YouTube calls it Creative Commons), and to videos whose owner agreed.

**Which videos don't work.** shhh doesn't sign in to YouTube and doesn't touch your browser. So it can't read private videos, videos for members, videos that ask for your age, and videos that aren't available in your country. Live streams work when they are over.

The videos come through [yt-dlp](https://github.com/yt-dlp/yt-dlp) and [FFmpeg](https://ffmpeg.org), two open source programs that come with shhh. YouTube changes often, and an older yt-dlp may then be refused. shhh asks GitHub for a newer one when a download fails for such a reason, and offers to get it. You can also look for one in Settings › Application › Updates. If a link doesn't work, see [Troubleshooting](troubleshooting.md#a-youtube-link-doesnt-work).
