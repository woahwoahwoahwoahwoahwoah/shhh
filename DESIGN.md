---
name: shhh website
description: Onyx black, white for what sounds or acts, laid out on a 61-key keyboard
colors:
  ground: "#000000"
  sheet: "#070707"
  panel: "#0d0d0d"
  raised: "#151515"
  hover: "#1c1c1c"
  line: "#1d1d1d"
  line-strong: "#2a2a2a"
  text: "#fafafa"
  text-muted: "#a8a8a8"
  text-quiet: "#858585"
  chord-note: "#3fb774"
  chord-bracket: "#6ee7a0"
  run-note: "#86b83e"
  run-bracket: "#b9e769"
  dash: "#f26b62"
  bar-line: "#ae8bf5"
  sounding-key: "#8ca9d4"
  wrong: "#e8837b"
typography:
  display:
    fontFamily: "Schibsted Grotesk"
    fontSize: "clamp(2.5rem, 1.35rem + 3.6vw, 4.5rem)"
    fontWeight: 640
    lineHeight: 1.02
    letterSpacing: "-0.028em"
  heading:
    fontFamily: "Schibsted Grotesk"
    fontSize: "clamp(1.8rem, 1.25rem + 1.75vw, 2.9rem)"
    fontWeight: 640
    lineHeight: 1.1
    letterSpacing: "-0.022em"
  body:
    fontFamily: "Schibsted Grotesk"
    fontSize: "1.0625rem"
    fontWeight: 400
    lineHeight: 1.62
  notation:
    fontFamily: "Cascadia Mono"
    fontSize: "1rem"
    fontWeight: 500
rounded:
  paper: "2px"
  key: "4px"
  button: "7px"
  window: "10px"
spacing:
  section: "clamp(5.5rem, 10vw, 10.5rem)"
  key: "calc(100% / 36)"
components:
  button-primary:
    backgroundColor: "#ffffff"
    textColor: "{colors.ground}"
    rounded: "{rounded.button}"
    padding: "0.55rem 1.15rem"
  button-secondary:
    backgroundColor: "{colors.raised}"
    textColor: "{colors.text}"
    rounded: "{rounded.button}"
    padding: "0.55rem 1.15rem"
  keycap:
    backgroundColor: "#222222"
    textColor: "{colors.text}"
    rounded: "{rounded.key}"
    typography: "{typography.notation}"
---

# Design

## Overview

The website uses the look of the application's default theme, Onyx. The ground is true black, surfaces are barely lighter, and hairlines separate things. White is kept for what sounds, acts or is read first. The tokens come from `src/ui/Theme.cpp` and `src/ui/SyntaxColors.cpp`.

The home page opens on a playable 61-key keyboard. It isn't a decoration. It shows in seconds what the program does, and it sets the grid of every page.

## Colors

- The greens belong to notation: chords and runs, as in the application. They never color a button, a link or a heading.
- The pale blue is a sounding key and the focus ring.
- Red is a wrong note, a dash in a sheet, or an error.
- Text uses three grays. The quiet one is for captions and labels and keeps a contrast above 4.5 to 1 on black.

## Typography

Schibsted Grotesk sets everything people read. Cascadia Mono sets notation, keys, file names and code, as in the application. Both are in `website/src/fonts` with their licenses. Headings are left aligned and rarely longer than two lines. Text is at most 66 characters wide.

## Layout

Every page has 36 columns, one for each white key from C2 to C7. Text starts one key in from the edge. Larger parts begin at an octave, every seven keys. Pictures of the application may run to the right edge.

Sections differ in composition: lanes, a guided picture, a ledger, a measured table, a pile of windows. A new section should not repeat the one before it.

## Elevation & Depth

Flat. Depth comes from lighter surfaces and hairlines. Only key caps have a skirt, because the application draws them that way.

## Shapes

What holds content is nearly square, 2 to 4 pixels. What is pressed is softer, 7 pixels. Pictures of windows have the 10 pixels of a real window.

## Components

- **Player**: roll, keyboard, sheet line, modes and the `=` key. It works with the keyboard, a mouse and touch.
- **Key cap**: a physical key a person presses, never a label.
- **Strata**: one passage of music in several stages over the same time axis, drawn from real data.
- **Drawing**: line figures on the sheet surface with a caption in the lower margin.
- **Ledger**: a problem on the left, the answer and its file on the right.
- **Steps**: numbered only where the order matters.

## Do's and Don'ts

- Do show the program at work, with real music in the public domain.
- Do say where a number comes from.
- Do keep motion to what the visitor started.
- Don't redraw, recolor or animate the serpent.
- Don't add gradients, glow, glass, icon cards or labels above headings.
- Don't use long dashes, semicolons or marketing phrases.
