#pragma once
#include <QColor>
#include <QString>

// How the note views look (Settings → Visual Viewer). Colors left unset follow the theme,
// so every theme keeps working; changes are announced through Bus::viewerStyleChanged.
struct ViewerStyle {
    enum Coloring { Syntax, ByPitch, Single };
    enum Density { Roomy, Normal, Compact };
    Coloring coloring = Syntax;
    QColor noteColor;        // Single: the color of every note (invalid = the theme's text color)
    QColor background;       // invalid = the theme's
    QColor highlight;        // current note, playhead and trail (invalid = the theme's accent)
    Density density = Normal;
    bool trail = true;       // recently played notes fade from the highlight color
    bool waveform = true;    // the activity timeline above the notes
    // Two pianos, each its own feature, both drawing keys the same way:
    //   the Visual Viewer's piano — a keyboard along one side of the note view, a key for each
    //     row of notes (each viewer turns it on or off itself);
    //   the Piano floater — notes falling onto a keyboard of all 61 keys.
    enum PianoSide { Left, Right };                     // the Visual Viewer's piano: which side of the notes
    enum KeyColors { ThemeKeys, Classic };              // keys in the theme's colors, or ivory and ebony
    enum KeyHighlight { HighlightColor, NoteColors };   // a sounding key in the highlight color, or in its note's color
    enum KeyLabels { NoLabels, NotesAndKeys, KeyLetters, NoteNames };  // none · note (C4) and key (t) · the key only · the note only
    // The Piano floater: the coming notes fall onto the keys, or the notes played rise from them
    // (each as long as its key was held).
    enum PianoMotion { Falling, Ascending };
    PianoSide pianoSide = Left;
    int pianoWidth = 56;         // px: the Visual Viewer piano's width
    int keyboardSize = 56;       // px: the Piano floater's keys, at most (they take up to 45% of its height)
    int fallHeight = 160;        // px: a Piano view of fixed size — room above the keys for the falling notes
    int keyboardOpacity = 100;   // %
    KeyColors keyColors = ThemeKeys;
    KeyHighlight keyHighlight = HighlightColor;
    KeyLabels keyLabels = NotesAndKeys;
    // The light on a sounding key (KeyLight): the theme's own unless you choose one; the Piano
    // floater uses the same unless you give it its own.
    QColor keyLight;             // invalid = the theme's (Palette::pianoKeys)
    QColor floaterKeyLight;      // invalid = the same as keyLight
    PianoMotion pianoMotion = Falling;
    // ---- The Piano Visualizer (the page and every Piano floater share these)
    // How the keys are drawn: Realistic (shaded, the way they always were), Flat, Glass (glossy,
    // see-through), Neon (dark keys outlined in light) or Minimal (outlines only).
    enum KeyStyle { Realistic, Flat, Glass, Neon, Minimal };
    // How long a key stays lit: as long as its note sounds (the note's length in the sheet's
    // timing), or exactly while its key is down.
    enum KeyHold { NoteLength, KeyDown };
    KeyStyle keyStyle = Realistic;
    QColor whiteKeyColor;        // invalid = from Key colors (the theme's, or ivory)
    QColor blackKeyColor;        // invalid = from Key colors (the theme's, or ebony)
    int keyRoundness = 100;      // % of the usual corner rounding (0–200)
    bool glow = true;            // sounding keys glow, a light that spreads above them
    int glowIntensity = 60;      // % (10–100)
    int glowSize = 28;           // px: how far the glow reaches above the keys (8–80)
    bool glowNotes = true;       // the next note glows as it lands
    int pressDepth = 100;        // % of the usual depth a key sinks when pressed (0–200)
    int releaseMs = 150;         // how gently a key comes back up (40–600 ms)
    KeyHold keyHold = NoteLength;
    bool noteStrip = true;       // the names of the sounding notes, along the bottom under their keys
    int fallSpeed = 100;         // % how fast the notes fall (50–250): faster shows less ahead

    static ViewerStyle load();
    void save() const;
    static const ViewerStyle& current();   // cached; updated on save
    QColor highlightOr(const QColor& themeAccent) const { return highlight.isValid() ? highlight : themeAccent; }
    // The light on a sounding key of the Visual Viewer's piano, or (floater) of the Piano floater.
    QColor keyLightFor(bool floater) const;
    static QStringList coloringNames() { return {"Syntax colors", "By pitch", "One color"}; }
    static QStringList densityNames() { return {"Roomy", "Normal", "Compact"}; }
    static QStringList pianoSideNames() { return {"Left", "Right"}; }
    static QStringList keyColorNames() { return {"Theme", "Classic"}; }
    static QStringList keyHighlightNames() { return {"Key light", "Note colors"}; }
    static QStringList keyLabelNames() { return {"None", "Notes and keys", "Keys to press", "Note names"}; }
    static QStringList pianoMotionNames() { return {"Falling", "Ascending"}; }
    static QStringList keyStyleNames() { return {"Realistic", "Flat", "Glass", "Neon", "Minimal"}; }
    static QStringList keyStyleDescriptions() {
        return {"Shaded keys with depth: each one sinks and fills with light as it plays.",
                "Clean, flat keys in solid colors, lit as a whole.",
                "Glossy keys you can see the light through, with a shine along the top.",
                "Dark keys drawn in lines of light — glowing brightest as they play.",
                "Just the outlines of the keys; the sounding ones fill with light."};
    }
    static QStringList keyHoldNames() { return {"For the note's length", "While the key is down"}; }
    // The look of a fresh install (the same as it always was), for Reset.
    static ViewerStyle defaults() { return ViewerStyle{}; }
    // Only the Piano Visualizer's own settings back to the defaults, the rest kept.
    void resetVisualizer();
};
