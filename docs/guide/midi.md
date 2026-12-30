# MIDI

shhh can listen to a MIDI keyboard and send what it plays to a MIDI device. Both are in the **MIDI** tab of the Session box and in Settings › Workspace, and both places show the same devices.

## Connecting devices

1. Plug the device in. shhh looks for devices every 2 seconds, so you don't need to restart it.
2. Choose it under **Input** or **Output** and press **Connect**.

The two are separate, and you can use one without the other. When a device is unplugged, shhh lets go of every note it had sounding and connects again when the device is back.

## MIDI output

While an output is connected, the notes go **only** there and no keys are pressed. This is for games and programs that read MIDI. Without an output, keys are pressed as usual. The tab always says which of the two it is.

Each note is sent as a note-on with its velocity and a note-off when its key is let go. When playback stops, the device goes or shhh closes, every note is let go, so none is left hanging.

**Keep MIDI Playing** (on by default) lets playback carry on whatever window is in front.

**88 Keys** (Session › Playing) plays a sheet from a MIDI file at its real pitch. A game has 61 keys, so notes beyond them are folded in by octaves. On a MIDI output with 88 Keys on, they sound where they were written. A single sheet can have 88 Keys of its own, under **Details** in Sheets.

## Playing with a MIDI keyboard

**Bridge MIDI to QWERTY** makes your MIDI keyboard press the computer keys of your game.

- Every note presses its key and lets it go when you let go of the note. Chords press all their keys together.
- It works on its own. The Autoplayer doesn't have to be running, and Manual and Automatic playback are not moved on by it.
- Only notes from C2 to C7 are pressed, because the game has no others. A note outside is not moved to another octave. The MIDI tab tells you which note it was.

In **Natural** mode, shhh follows the bridged notes as your playing, with Note Assist if it is on.

## Virtual MIDI outputs

The **+** beside Output creates a MIDI device of shhh's own. Other programs on your PC, such as a music program or a visualizer, see it as an input and can choose it.

Windows can't create MIDI devices by itself. shhh uses the driver that comes with **loopMIDI**, a free program by Tobias Erichsen, which you install yourself. shhh never installs a driver, and says so when there is none.

## Velocity

Velocity is how hard a note is struck, from 1 (softest) to 127 (hardest). It only matters for a MIDI output, because a key press in a game has no velocity.

| Mode | How hard notes play |
| --- | --- |
| **From the sheet** | As in the MIDI file, key by key. The default |
| **Constant** | Every note the same |
| **Randomized** | Between a lowest and a highest, changing only a little from note to note |
| **Dynamic** | Rising, falling, swelling or in waves through the sheet |
| **Curve** | A curve you draw, or one of the presets Linear, Log, Exp and S-curve. **Smooth** softens sudden jumps |
| **Playing speed** | Faster passages play harder |

The switch beside the mode turns velocity off. Every note then plays at 100. A velocity you gave a single note in the Visual Viewer comes before the mode.

## Sustain

With an output connected, [sustain](playback.md#holding-notes-and-sustain) makes the notes ring on there instead of pressing the pedal key. A pedal of the sheet's own is also sent as MIDI pedal (controller 64), down and up at the times in the sheet.

## Tracks

A sheet from a MIDI file with more than one track lists them in the MIDI tab. Uncheck a track and its notes are left out of playing and of every view. Check it again and they are back. The file is not imported again.
