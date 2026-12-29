#include "ViewerStyle.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "ui/Theme.h"

#include <algorithm>

namespace {
constexpr int kNeonBefore = 3;

ViewerStyle& cache() {
    static ViewerStyle s = ViewerStyle::load();
    return s;
}
QColor colorFrom(const QVariant& v) {
    const QColor c(v.toString());
    return c.isValid() ? c : QColor();
}
QString nameOf(const QColor& c) { return c.isValid() ? c.name() : QString(); }
}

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
    v.keyboardOpacity = std::clamp(s.value("viewer/keyboardOpacity", 100).toInt(), 30, 100);
    const int colorsBefore = s.value("piano/keyStyle", 0).toInt() == kNeonBefore ? int(Dark) : std::clamp(s.value("viewer/keyColors", 0).toInt(), 0, 1);
    v.keyColors = KeyColors(std::clamp(s.value("viewer/sideKeyColors", colorsBefore).toInt(), 0, 2));
    v.keyHighlight = KeyHighlight(std::clamp(s.value("viewer/keyHighlight", 0).toInt(), 0, 1));
    v.keyLabels = KeyLabels(std::clamp(s.value("viewer/keyLabels", 1).toInt(), 0, 3));
    v.keyLight = colorFrom(s.value("viewer/keyLight"));
    v.whiteKeyColor = colorFrom(s.value("piano/whiteKeyColor"));
    v.blackKeyColor = colorFrom(s.value("piano/blackKeyColor"));
    return v;
}

void ViewerStyle::save() const {
    QSettings& s = Paths::settings();
    s.setValue("viewer/coloring", int(coloring));
    s.setValue("viewer/noteColor", nameOf(noteColor));
    s.setValue("viewer/background", nameOf(background));
    s.setValue("viewer/highlight", nameOf(highlight));
    s.setValue("viewer/density", int(density));
    s.setValue("viewer/trail", trail);
    s.setValue("viewer/waveform", waveform);
    s.setValue("viewer/pianoSide", int(pianoSide));
    s.setValue("viewer/pianoWidth", std::clamp(pianoWidth, 28, 160));
    s.setValue("viewer/keyboardOpacity", std::clamp(keyboardOpacity, 30, 100));
    s.setValue("viewer/sideKeyColors", int(keyColors));
    s.setValue("viewer/keyHighlight", int(keyHighlight));
    s.setValue("viewer/keyLabels", int(keyLabels));
    s.setValue("viewer/keyLight", nameOf(keyLight));
    s.setValue("piano/whiteKeyColor", nameOf(whiteKeyColor));
    s.setValue("piano/blackKeyColor", nameOf(blackKeyColor));
    s.sync();
    cache() = *this;
    emit Bus::instance().viewerStyleChanged();
}

const ViewerStyle& ViewerStyle::current() { return cache(); }

QColor ViewerStyle::keyLightOrTheme() const { return keyLight.isValid() ? keyLight : Theme::p().pianoKeys; }
