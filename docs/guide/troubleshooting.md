# Troubleshooting

## No notes play in the game

1. **Is the game in front?** Click into it after you press Start. shhh never sends notes to its own window.
2. **Is the piano open?** Press `t` yourself. If you hear nothing, the game isn't listening to keys yet.
3. **Is a target window set?** With **Target window** chosen in Session › Target, notes only go to that program. Choose **System-wide** to send them to whatever is in front.
4. **Is a MIDI output connected?** Then no keys are pressed at all. Disconnect it in Session › MIDI.
5. **Does the game run as administrator?** Windows doesn't let a normal program send keys to one that does. Start the game normally, or start shhh as administrator too.

## Some notes are missing or wrong

- Black keys are played with Shift. If they come out as white keys, the game may be too slow to notice Shift. Choose the **Slow** playback profile, which holds each key longer.
- If fast passages lose notes, the game can't keep up. Lower the speed, or choose a shorter key hold.
- Hold no keys yourself while Automatic plays. Shift, Ctrl and Alt change what the game receives.
- Notes marked **+1** or **(−1)** lie outside the 61 keys and were moved by an octave.

## The rhythm is off

- A text sheet has no rhythm of its own, only the order of the notes. Its dashes and line breaks are hints. MIDI sheets keep the real timing.
- If you edited a sheet that came from a MIDI file, its original timing no longer fits and was dropped. Import the file again to get it back.
- Look at Session › Playing. **Original** ignores Note Configuration, **Configured** uses it.
- Check the speed in Session › Sound.

## Keys don't react

- `F1` or another key may be taken by the game or by another program. Choose a different one in Settings › Keyboard Shortcuts.
- Playback keys work while a session is running. Press Start first.
- If your game runs as administrator, shhh can't see keys pressed in it unless it runs as administrator too.

## A key seems stuck

Press **Stop**. shhh lets go of every key it holds. If the pedal seems stuck, tap the pedal key (`Space`) once in the game.

## I hear no difference after humanizing

- The pedal needs **Sustain** in Session › Sound, set to **Pedal**. In a game the pedal key has to be the right one, and some games have no pedal.
- Loudness is only heard on a [MIDI output](midi.md). Key presses are always equally loud.
- The timing changes are a few milliseconds, as with a good player. For more, raise **Drift** and **Starts** on the [Smart Humanization](smart-humanization.md) page and press Start Humanization again.
- With **Configured** in Session › Playing, your own Note Configuration may set the pace instead of the sheet. The page tells you when that's so.

## The sound of the PC isn't heard

This is about the [Listening floater](listening-floater.md).

- It listens to the device Windows plays through. Check in Windows which one that is.
- *No piano in this sound* means that shhh hears something but no struck, fading notes. Turn up a quiet piano, or read the recording with the [Audio Reader](audio-reader.md) instead.
- If the page says that the Microsoft Visual C++ Redistributable is missing, install it from the link shown there and start shhh again.
- When notes go missing, `listening.json` in shhh's data folder tells how the last 20 takes went: how much sound came in, whether any was lost on the way, how long the engines needed, and how many notes were left out as unsure or as another instrument.

## Reading a recording is slow

The Shhh Audio Engine needs time, above all on a processor with few cores. Close other programs, or choose **Legacy** for a quick look. If it says that there isn't enough memory, it needs about 1 GB free.

## A YouTube link doesn't work

shhh says why, and **Show details** has the messages of the download.

| Message | What to do |
| --- | --- |
| **YouTube refused the download** | Try again in a few minutes. If a button offers a newer yt-dlp, take it |
| **YouTube's answer couldn't be understood** | YouTube has changed something. Look for a newer yt-dlp in Settings › Application › Updates |
| **YouTube wants a sign in from this connection** | YouTube takes your connection for a robot. This often ends after some hours, and sooner without a VPN |
| **This video is private**, **for members only**, or asks for your age | shhh doesn't sign in to YouTube, so it can't read these |
| **A part of shhh is missing** or **damaged** | An antivirus program may have removed it. Unpack the zip again |

You can always read a file instead: a video or recording you have, or whatever plays on your PC with the [Listening floater](listening-floater.md).

## The Sheet Library is empty

The first start reads all boards and needs a connection. Press **Refresh** in the Sheet Library to try again. shhh says how many boards it couldn't reach. Trello sometimes asks programs to slow down, so it can help to wait a few minutes.

## shhh doesn't open

- Unpack the zip completely before you start `shhh.exe`, and keep the `app` folder beside it.
- shhh may already be running. Look for its icon beside the clock.
- An antivirus program may have removed a file. Unpack the zip again and see whether a file is missing.

If it still doesn't open, rename the folder `%LOCALAPPDATA%\shhh` and start it once more. If it opens now, something in the old folder was the cause. Your sheets are still in it.

## Reporting a problem

[Open an issue on GitHub](https://github.com/woahwoahwoahwoahwoahwoah/shhh/issues) and describe what you did, what you expected and what happened. The version is under Help › About shhh. A sheet that shows the problem helps a lot.
