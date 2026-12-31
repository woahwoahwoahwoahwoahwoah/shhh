# Frequently asked questions

## About shhh

### What does shhh do?

It plays piano sheets in games that use your computer keyboard as a piano, by pressing the keys in time. It can also follow while you play yourself, turn recordings and scores into sheets, and send everything to MIDI devices.

### Is it free?

Yes. shhh is open source under the GNU General Public License 3.0. There is no paid version, no account and no advertising.

### Does it work on a Mac, on Linux or on a phone?

No. It is a Windows program and uses Windows for its key presses, sound and text recognition.

### Which games does it work with?

With any game or website where the computer keys play a piano with the usual 61-key layout, such as the pianos in Roblox. Games that read MIDI work through a [MIDI output](midi.md).

### Can I get banned for using it?

shhh doesn't change a game, doesn't read its memory and doesn't inject anything. It sends ordinary key presses. That doesn't mean every game allows it. Some have rules against automatic input, so read the rules of the game and decide for yourself.

### Does shhh send anything about me?

No. There is no tracking and no account. It connects to the internet for four things: the public boards and score collections of the Sheet Library, the files you choose there, links you paste, and the question to GitHub whether a new version is out. Recordings, videos, PDFs and sheets stay on your PC.

## Sheets

### Where do the sheets come from?

From public Trello boards of the virtual piano community. shhh shows who arranged a sheet and where it was posted. You can add boards of your own.

### Can I use sheets from a website?

Yes. Copy the text and paste it with **Edit sheet** in the Autoplayer or drop it on the Sheets page.

### Why does a text sheet have no rhythm?

Because the notation only says which notes come after one another. Use Manual to give it your own rhythm, set pauses in Note Configuration, or look for a MIDI file of the piece.

### Can I turn a YouTube video into a sheet?

Yes. Paste its link into the Audio Reader, which reads the sound, or into the Synthesia Video Reader if the video shows keys that light up. [YouTube links](transcription.md#youtube-links) explains both.

YouTube's terms allow downloads only where YouTube or the owner of the video allows them. So use it for your own videos, for videos with an open license, and where you have permission.

### Are transcribed notes exact?

From MIDI files and scores, yes. From recordings, videos and PDFs, mostly, depending on the source. shhh marks the notes it is unsure of, so you know where to look.

## Playing

### Why does shhh pause when I change windows?

Because the notes would go to the window you changed to. With **Target window** in Session › Target, that is any window but the one you chose. With **System-wide**, it's only shhh's own window. With **Auto Resume** it carries on when you come back.

### Can it play in the background while I do something else?

Not with key presses, because Windows sends those to the window in front. With a MIDI output it can. **Keep MIDI Playing** is on by default.

### How do I make it sound more human?

Press **Start Humanization** on the [Smart Humanization](smart-humanization.md) page. An AI pianist adds the pedal and decides how loud each note is, and the timing gets small random changes. Your original stays in the sheet. Turn on **Humanize every sheet** beside it, and shhh does this for each sheet you load.

For your own touch, choose **Configured** in Session › Playing and try a profile in [Note Configuration](note-configuration.md). A little variation and chord spread do more than random mistakes.

### Can I record what is played?

Yes, with the [Recorder](floaters.md#recorder). It keeps your own notes as well as shhh's, and turns them into a sheet if you like.

## Updating

### Do I lose anything when I update?

No. Sheets, settings and themes are stored outside the program's folder.

### Why doesn't shhh install updates by itself?

Versions 0.8.0 to 0.9.2 did. Antivirus programs distrust a program that replaces itself, and shhh isn't signed yet. Since 0.9.3 shhh tells you about a new version and opens the page where you get it. See [Updates](updates.md).
