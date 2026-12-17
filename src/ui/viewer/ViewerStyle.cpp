#include "ViewerStyle.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "ui/Theme.h"

#include <algorithm>

namespace {
ViewerStyle& cache() {
    static ViewerStyle s = ViewerStyle::load();
    return s;
}
QColor colorFrom(const QVariant& v) {
    const QColor c(v.toString());
    return c.isValid() ? c : QColor();
}
} // namespace

ViewerStyle ViewerStyle::load() {
    QSettings& s = Paths::settings();
    ViewerStyle v;
    v.coloring = Coloring(std::clamp(s.value("viewer/coloring", 0).toInt(), 0, 2));
    v.noteColor = colorFrom(s.value("viewer/noteColor"));
    v.background = colorFrom(s.value("viewer/background"));
    v.highlight = colorFrom(s.value("viewer/highlight"));
    v.density = Density(std::clamp(s.value("viewer/density", 1).toInt(), 0, 2));
    v.trail = s.value("viewer/trail", true).toBool();
    v.waveform = s.value("viewer/waveform", true).toBool();
    v.pianoSide = PianoSide(std::clamp(s.value("viewer/pianoSide", 0).toInt(), 0, 1));
    v.pianoWidth = std::clamp(s.value("viewer/pianoWidth", 56).toInt(), 28, 160);
    v.keyboardSize = std::clamp(s.value("viewer/keyboardSize", 56).toInt(), 24, 140);
    v.fallHeight = std::clamp(s.value("viewer/fallHeight", 160).toInt(), 0, 400);
    v.keyboardOpacity = std::clamp(s.value("viewer/keyboardOpacity", 100).toInt(), 30, 100);
    v.keyColors = KeyColors(std::clamp(s.value("viewer/keyColors", 0).toInt(), 0, 1));
    v.keyHighlight = KeyHighlight(std::clamp(s.value("viewer/keyHighlight", 0).toInt(), 0, 1));
    v.keyLabels = KeyLabels(std::clamp(s.value("viewer/keyLabels", 1).toInt(), 0, 3));
    v.pianoMotion = PianoMotion(std::clamp(s.value("viewer/pianoMotion", 0).toInt(), 0, 1));
    v.keyLight = colorFrom(s.value("viewer/keyLight"));
    v.floaterKeyLight = colorFrom(s.value("viewer/floaterKeyLight"));
    v.keyStyle = KeyStyle(std::clamp(s.value("piano/keyStyle", 0).toInt(), 0, 4));
    v.whiteKeyColor = colorFrom(s.value("piano/whiteKeyColor"));
    v.blackKeyColor = colorFrom(s.value("piano/blackKeyColor"));
    v.keyRoundness = std::clamp(s.value("piano/keyRoundness", 100).toInt(), 0, 200);
    v.glow = s.value("piano/glow", true).toBool();
    v.glowIntensity = std::clamp(s.value("piano/glowIntensity", 60).toInt(), 10, 100);
    v.glowSize = std::clamp(s.value("piano/glowSize", 28).toInt(), 8, 80);
    v.glowNotes = s.value("piano/glowNotes", true).toBool();
    v.pressDepth = std::clamp(s.value("piano/pressDepth", 100).toInt(), 0, 200);
    v.releaseMs = std::clamp(s.value("piano/releaseMs", 150).toInt(), 40, 600);
    v.keyHold = KeyHold(std::clamp(s.value("piano/keyHold", 0).toInt(), 0, 1));
    v.noteStrip = s.value("piano/noteStrip", true).toBool();
    v.fallSpeed = std::clamp(s.value("piano/fallSpeed", 100).toInt(), 50, 250);
    return v;
}

void ViewerStyle::resetVisualizer() {
    const ViewerStyle d;
    keyStyle = d.keyStyle;
    whiteKeyColor = d.whiteKeyColor;
    blackKeyColor = d.blackKeyColor;
    keyRoundness = d.keyRoundness;
    glow = d.glow;
    glowIntensity = d.glowIntensity;
    glowSize = d.glowSize;
    glowNotes = d.glowNotes;
    pressDepth = d.pressDepth;
    releaseMs = d.releaseMs;
    keyHold = d.keyHold;
    noteStrip = d.noteStrip;
    fallSpeed = d.fallSpeed;
}

void ViewerStyle::save() const {
    QSettings& s = Paths::settings();
    s.setValue("viewer/coloring", int(coloring));
    s.setValue("viewer/noteColor", noteColor.isValid() ? noteColor.name() : QString());
    s.setValue("viewer/background", background.isValid() ? background.name() : QString());
    s.setValue("viewer/highlight", highlight.isValid() ? highlight.name() : QString());
    s.setValue("viewer/density", int(density));
    s.setValue("viewer/trail", trail);
    s.setValue("viewer/waveform", waveform);
    s.setValue("viewer/pianoSide", int(pianoSide));
    s.setValue("viewer/pianoWidth", std::clamp(pianoWidth, 28, 160));
    s.setValue("viewer/keyboardSize", std::clamp(keyboardSize, 24, 140));
    s.setValue("viewer/fallHeight", std::clamp(fallHeight, 0, 400));
    s.setValue("viewer/keyboardOpacity", std::clamp(keyboardOpacity, 30, 100));
    s.setValue("viewer/keyColors", int(keyColors));
    s.setValue("viewer/keyHighlight", int(keyHighlight));
    s.setValue("viewer/keyLabels", int(keyLabels));
    s.setValue("viewer/pianoMotion", int(pianoMotion));
    s.setValue("viewer/keyLight", keyLight.isValid() ? keyLight.name() : QString());
    s.setValue("viewer/floaterKeyLight", floaterKeyLight.isValid() ? floaterKeyLight.name() : QString());
    s.setValue("piano/keyStyle", int(keyStyle));
    s.setValue("piano/whiteKeyColor", whiteKeyColor.isValid() ? whiteKeyColor.name() : QString());
    s.setValue("piano/blackKeyColor", blackKeyColor.isValid() ? blackKeyColor.name() : QString());
    s.setValue("piano/keyRoundness", std::clamp(keyRoundness, 0, 200));
    s.setValue("piano/glow", glow);
    s.setValue("piano/glowIntensity", std::clamp(glowIntensity, 10, 100));
    s.setValue("piano/glowSize", std::clamp(glowSize, 8, 80));
    s.setValue("piano/glowNotes", glowNotes);
    s.setValue("piano/pressDepth", std::clamp(pressDepth, 0, 200));
    s.setValue("piano/releaseMs", std::clamp(releaseMs, 40, 600));
    s.setValue("piano/keyHold", int(keyHold));
    s.setValue("piano/noteStrip", noteStrip);
    s.setValue("piano/fallSpeed", std::clamp(fallSpeed, 50, 250));
    s.sync();
    cache() = *this;
    emit Bus::instance().viewerStyleChanged();
}

const ViewerStyle& ViewerStyle::current() { return cache(); }

QColor ViewerStyle::keyLightFor(bool floater) const {
    if (floater && floaterKeyLight.isValid()) return floaterKeyLight;
    return keyLight.isValid() ? keyLight : Theme::p().pianoKeys;
}
