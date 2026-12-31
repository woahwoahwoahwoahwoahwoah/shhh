# Updates

shhh tells you when there is a new version. You download it yourself.

## When a new version is out

shhh asks GitHub for the latest release when it starts, and again every few hours while it runs. If there is a newer one, a window shows what is new, and an **Update** button appears in the top bar.

1. Press **Open the download page**. The release opens in your browser.
2. Download the file named `shhh-<version>-windows-x64.zip` and unpack it into a new folder.
3. Close shhh and start `shhh.exe` in the new folder. Your sheets, settings, themes, recordings and backups are there right away, because they are stored in another place.
4. When everything works, delete the old folder.

If shhh starts with Windows, turn **Start with Windows** off and on once in the new version. Otherwise Windows keeps opening the old one.

**Skip this version** hides the offer until the next release. To look for a new version yourself, go to Settings › Application › Updates or to Help › About shhh. If you don't want shhh to ask GitHub at all, turn off **Check for updates**.

![The Updates group in the settings, with a button to check now, the switch for checking and the line for YouTube links](../screenshots/settings-updates.webp)

## Why shhh doesn't install updates by itself

Versions 0.8.0 to 0.9.2 did. But a program that downloads a new version of itself, replaces its own files and starts again looks like malware to antivirus programs, as long as it isn't signed. Windows Defender blocked 0.9.2 by mistake. The code for it is still in the project and is meant to come back once shhh is signed.

If you have one of those versions, **Update now** installs 0.9.3 by itself one last time. After that, you download new versions yourself.

## yt-dlp

yt-dlp is the part of shhh that gets videos from [YouTube links](transcription.md#youtube-links). Each version of shhh brings one, and most of the time that is enough. When YouTube changes something, a newer one may be needed before the next version of shhh is out.

**YouTube links** in Settings › Application › Updates says which one you have, looks for a newer one and gets it. shhh only looks when you press the button, or when a download was refused. The new one comes from [yt-dlp's page on GitHub](https://github.com/yt-dlp/yt-dlp/releases), has to match the checksum GitHub gives for it, and has to start once before shhh uses it. It is kept in shhh's data folder. If it ever stops working, shhh goes back to the one it came with.

## Is it the original file?

Download shhh only from [its page on GitHub](https://github.com/woahwoahwoahwoahwoahwoah/shhh/releases) or [on SourceForge](https://sourceforge.net/projects/shhh/files/latest/download). GitHub shows a SHA-256 checksum beside every file of a release. [Installation](installation.md#if-windows-shows-a-warning) describes how to compare it with the one of your file.

## Coming from 0.7.2 or earlier

It works the same way. Download the latest version, unpack it and use the new folder. Your sheets and settings are there when you start it.
