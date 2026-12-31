# Installation

shhh comes as a zip file. You unpack it and start it. There is no installer, and nothing is written to the Windows folder.

## System requirements

| | |
| --- | --- |
| Windows | Windows 10 or 11, 64-bit |
| Disk space | About 700 MB for shhh itself, plus your sheets and recordings |
| Memory | The Shhh Audio Engine uses about 1 GB while it listens to a recording. Playing needs far less |
| Processor | Any 64-bit processor. Reading audio is faster on one with AVX2 |
| Internet | Only for the Sheet Library, the score search, links you paste and updates. Everything else works offline |

Two things are optional:

- **Microsoft Visual C++ Redistributable (x64).** The Legacy audio engine and the Listening floater need it. Most PCs have it already. When it is missing, shhh says so and links to Microsoft's page.
- **loopMIDI** by Tobias Erichsen. You only need it to create virtual MIDI devices. See [MIDI](midi.md#virtual-midi-outputs).

## Download and start

1. Get the latest `shhh-…-windows-x64.zip` from the [releases on GitHub](https://github.com/woahwoahwoahwoahwoahwoah/shhh/releases/latest).
2. Unpack it into a folder of your own, for example in Documents. Avoid `Program Files`, because Windows protects that folder and shhh could not update itself there.
3. Open the folder and start `shhh.exe`. The `app` folder beside it has the files shhh needs, so keep the two together.

Unpack the zip completely before you start shhh. Started from inside the zip, it can't find the files it needs.

## If Windows shows a warning

The program is not signed with a paid certificate, so Windows may say that it protected your PC. If you downloaded the zip from the page above, choose **More info** and then **Run anyway**.

You can check that the download is the original one. GitHub shows a SHA-256 checksum beside every file of a release. Compare it with the one of your file:

```powershell
Get-FileHash .\shhh-0.9.25-windows-x64.zip
```

## The first start

shhh reads the public boards of the virtual piano community before its window opens for the first time. The start screen shows how far it is. This takes a few minutes and happens once. Without a connection shhh opens anyway and reads them later.

After that, the About window opens. **How to Use** in it is a guide you can search. You find it again under **Help** at the top right.

## Updating

From version 0.8.0 on, shhh updates itself. [Updates](updates.md) explains how. If you use 0.7.2 or an older version, download the new zip once by hand, unpack it and use the new folder. Your sheets and settings are kept, because they are stored somewhere else.

## Where your data is

Everything you make is stored in `%LOCALAPPDATA%\shhh`, away from the program. You can move, replace or delete the program's folder without losing a sheet. [Files and extensions](files-and-extensions.md) lists what is in there.

## Removing shhh

1. If you turned on **Start with Windows**, turn it off in Settings › Application.
2. Choose **Exit shhh** at the bottom of the sidebar.
3. Delete the program's folder.
4. To delete your sheets and settings as well, delete `%LOCALAPPDATA%\shhh`.
