# Updates

shhh updates itself since version 0.8.0. You decide when.

## When a new version is out

shhh asks GitHub for the latest release when it starts, and again every few hours while it runs. If there is a newer one, a window shows what is new, and an **Update** button appears in the top bar.

1. Press **Update now**. The new version is downloaded while you go on using shhh. You can close the window, the button in the top bar shows how far it is.
2. When it is ready, press **Restart and install**. shhh closes, puts the new files in place and opens again as you left it. You can also leave it for the next time shhh starts.

**Skip this version** hides the offer until the next release. To look for a new version yourself, go to Settings › Application › Updates or to Help › About shhh.

## Updates without asking

With **Install updates by itself** in Settings › Application › Updates, shhh downloads a new version in the background and installs it the next time it starts. It is on in a new shhh since version 0.9.2. Turn it off if you want to be asked first. If you already used shhh before, the switch stays as you had it.

If you don't want shhh to ask GitHub at all, turn off **Check for updates**.

![The Updates group in the settings, with a button to check now, the two switches and the line for YouTube links](../screenshots/settings-updates.webp)

## yt-dlp

yt-dlp is the part of shhh that gets videos from [YouTube links](transcription.md#youtube-links). Each version of shhh brings one, and most of the time that is enough. When YouTube changes something, a newer one may be needed before the next version of shhh is out.

**YouTube links** in Settings › Application › Updates says which one you have, looks for a newer one and gets it. shhh only looks when you press the button, or when a download was refused. The new one comes from [yt-dlp's page on GitHub](https://github.com/yt-dlp/yt-dlp/releases), has to match the checksum GitHub gives for it, and has to start once before shhh uses it. It is kept in shhh's data folder. If it ever stops working, shhh goes back to the one it came with.

## What an update changes

Only the program's own files, and only those that are different in the new version. Your sheets, settings, themes, recordings and backups are stored in another place and are not touched. Files of your own that you put into shhh's folder stay as they are.

A backup called *Before updating to …* is made as well. You find it in Settings › Application › Backups.

## How shhh keeps it safe

- The update comes only from [shhh's own page on GitHub](https://github.com/woahwoahwoahwoahwoahwoah/shhh/releases). shhh refuses to load it from anywhere else.
- GitHub gives a SHA-256 checksum for every file of a release. If the download doesn't match it, shhh deletes the download and opens nothing in it.
- Every file inside is compared with a list that belongs to the release, before it is put in place.
- The files of your current version are kept until the new one has opened. If it doesn't open, or the PC goes off in the middle, shhh puts them back and tells you.
- An interrupted download goes on where it stopped.

## When it doesn't work

| Message | What to do |
| --- | --- |
| **This copy of shhh doesn't come from a release zip** | You built shhh yourself or moved single files. Download the release instead |
| **Windows doesn't let shhh write to its own folder** | Move the folder out of `Program Files`, for example to Documents |
| **… is in use by another program** | Close other copies of shhh and try again. An antivirus program can also hold a file for a moment |
| **The download doesn't match the checksum** | Try again. If it keeps happening, download the release in your browser |

You can always update by hand: download the zip, unpack it into a new folder and use that one.

## Coming from 0.7.2 or earlier

Those versions only tell you about a new release. Download the latest one once by hand. Your sheets and settings are there when you start it.
