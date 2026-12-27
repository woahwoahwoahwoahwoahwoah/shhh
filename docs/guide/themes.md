# Themes

Themes are in Settings › Themes & Appearance. A click on one uses it at once.

## Built-in themes

| Theme | Look |
| --- | --- |
| **Onyx** | True black and white. The default |
| **Midnight** | Dark graphite with soft contrast |
| **White** | Bright, like paper |

They can't be changed or deleted, but **Customize** in a theme's **⋯** menu starts a theme of your own from one.

![Themes in the settings: White, Onyx and Midnight, and a card to create your own](../screenshots/themes.webp)

## Making your own

**Create theme** opens the Theme Editor. It has these parts:

- **Colors**: accent, text, surfaces, borders, and the colors for success, warnings and errors.
- **Interface**: dark or light, how round corners are, and the light along the edge of cards.
- **Piano**: the light on a sounding key.
- **Glass**: see below.
- **Note colors**: notes, chords, runs, dashes and bar lines.

The preview compares your changes with what is saved. **Live in app** shows the theme on all of shhh while you edit.

A readability check looks at text, buttons and messages. If something is hard to read, **Fix contrast** corrects it.

## Glass and a background picture

Glass makes the surfaces of shhh see-through over a picture or a soft wash of the theme's colors. It is off by default and belongs to each theme.

You can set how frosted, transparent, blurred and dark it is, and use a PNG, JPEG, WebP or GIF picture. Animated GIFs move while shhh is in front, and stand still behind your game. The picture is always darkened enough for text to stay readable.

Glass shows your picture, not your desktop. The windows behind shhh are not visible through it.

## Sharing a theme

**Export** in the ⋯ menu writes a `.shhhtheme` file with everything in it, the background picture included. Drop such a file on the page to import it. shhh checks the file first, and asks if you already have a theme of that name.

Theme files are plain JSON, so you can also write one by hand. This is a small one:

```json
{
  "format": "shhh-theme",
  "version": 1,
  "name": "Harbor",
  "dark": true,
  "colors": {
    "accent": "#4fb3bf", "text": "#ecedef", "text2": "#a1a4ab",
    "sheet": "#0f1012", "panel": "#13202a", "bg": "#09090b", "border": "#1d1f23"
  },
  "interface": { "radius": 1.3, "edgeLight": 0.08 },
  "noteColors": { "note": "#ffcc66", "runNote": "#66ccff" }
}
```

`format`, `version`, a name and at least five colors are required. Colors that are missing come from a built-in theme, dark or light. `radius` goes from 0.4 to 1.6 and `edgeLight` from 0 to 0.12.

## Motion

**Reduce motion** turns off animations, such as floaters fading in. **Compact sidebar** makes the sidebar narrower.
