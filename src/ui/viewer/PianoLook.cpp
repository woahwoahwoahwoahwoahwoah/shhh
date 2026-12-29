#include "PianoLook.h"
#include "core/Paths.h"

#include <QCoreApplication>
#include <algorithm>
#include <cmath>

namespace {
struct Field {
    const char* key;
    bool PianoLook::* flag = nullptr;
    int PianoLook::* number = nullptr;
    QColor PianoLook::* color = nullptr;
    int min = 0, max = 0;
};

constexpr Field onOff(const char* key, bool PianoLook::* m) { return {key, m}; }
constexpr Field amount(const char* key, int PianoLook::* m, int min, int max) { return {key, nullptr, m, nullptr, min, max}; }
constexpr Field tint(const char* key, QColor PianoLook::* m) { return {key, nullptr, nullptr, m}; }

constexpr Field kFields[] = {
    amount("noteColors", &PianoLook::noteColors, 0, 3),
    tint("noteColor", &PianoLook::noteColor),
    tint("background", &PianoLook::background),
    amount("noteWidth", &PianoLook::noteWidth, 30, 100),
    amount("noteCorners", &PianoLook::noteCorners, 0, 100),
    onOff("glow", &PianoLook::glow),
    amount("glowIntensity", &PianoLook::glowIntensity, 5, 100),
    amount("bloom", &PianoLook::bloom, 0, 2),
    onOff("fadeIn", &PianoLook::fadeIn),
    amount("fadeInMs", &PianoLook::fadeInMs, 60, 800),
    amount("motion", &PianoLook::motion, 0, 1),
    amount("fallSpeed", &PianoLook::fallSpeed, 50, 250),
    onOff("noteLabels", &PianoLook::noteLabels),
    amount("noteLabelNames", &PianoLook::noteLabelNames, 0, 1),
    amount("noteLabelPlace", &PianoLook::noteLabelPlace, 0, 1),
    amount("noteLabelFont", &PianoLook::noteLabelFont, 0, 1),
    amount("noteLabelWeight", &PianoLook::noteLabelWeight, 0, 3),
    amount("noteLabelSize", &PianoLook::noteLabelSize, 60, 160),
    tint("noteLabelColor", &PianoLook::noteLabelColor),
    onOff("line", &PianoLook::line),
    tint("lineColor", &PianoLook::lineColor),
    amount("lineBrightness", &PianoLook::lineBrightness, 5, 100),
    amount("lineThickness", &PianoLook::lineThickness, 1, 6),
    onOff("sparks", &PianoLook::sparks),
    amount("sparkIntensity", &PianoLook::sparkIntensity, 10, 100),
    amount("sparkCount", &PianoLook::sparkCount, 0, 2),
    onOff("keyLight", &PianoLook::keyLight),
    amount("lightColors", &PianoLook::lightColors, 0, 1),
    tint("lightColor", &PianoLook::lightColor),
    onOff("beams", &PianoLook::beams),
    amount("beamIntensity", &PianoLook::beamIntensity, 5, 100),
    amount("beamHeight", &PianoLook::beamHeight, 10, 100),
    amount("beamFade", &PianoLook::beamFade, 0, 2),
    amount("keyStyle", &PianoLook::keyStyle, 0, 4),
    amount("keyColors", &PianoLook::keyColors, 0, 2),
    tint("whiteKeys", &PianoLook::whiteKeys),
    tint("blackKeys", &PianoLook::blackKeys),
    amount("keyRoundness", &PianoLook::keyRoundness, 0, 200),
    amount("keyOpacity", &PianoLook::keyOpacity, 30, 100),
    amount("keySize", &PianoLook::keySize, 40, 250),
    amount("pressDepth", &PianoLook::pressDepth, 0, 200),
    amount("releaseMs", &PianoLook::releaseMs, 40, 600),
    amount("keyHold", &PianoLook::keyHold, 0, 1),
    onOff("octaveLabels", &PianoLook::octaveLabels),
    onOff("soundingLabels", &PianoLook::soundingLabels),
    onOff("otherLabels", &PianoLook::otherLabels),
    amount("keyLabelNames", &PianoLook::keyLabelNames, 0, 2),
    onOff("noteStrip", &PianoLook::noteStrip),
};

QColor colorFrom(const QVariant& v) {
    const QColor c = QColor::fromString(v.toString());
    return c.isValid() ? c : QColor();
}

QString path(int style, const char* key) { return QStringLiteral("piano/%1/%2").arg(PianoLook::styleKey(style), QLatin1StringView(key)); }

constexpr const char* kMoved = "piano/ownStyles";
constexpr const char* kChosen = "piano/style";
}

QString PianoLook::styleKey(int style) {
    static const QStringList keys{QStringLiteral("matching"), QStringLiteral("night"), QStringLiteral("letters")};
    return keys.value(std::clamp(style, 0, kStyles - 1));
}

int PianoLook::styleFrom(const QString& key) {
    for (int i = 0; i < kStyles; ++i) if (styleKey(i) == key) return i;
    return -1;
}

QStringList PianoLook::keyStyleDescriptions() {
    return {"Looks like a real piano. Keys go down and light up.",
            "Plain colors without shading.",
            "Shiny keys that look like glass.",
            "Dark keys with glowing edges.",
            "Only the outlines of the keys."};
}

PianoLook PianoLook::defaults(int style) {
    PianoLook l;
    l.style = std::clamp(style, 0, kStyles - 1);
    if (l.style == Night) {
        l.noteWidth = 52;
        l.noteCorners = 100;
        l.glow = true;
        l.glowIntensity = 55;
        l.bloom = SubtleBloom;
        l.lineBrightness = 90;
        l.lineThickness = 2;
        l.sparks = true;
        l.beams = false;
        l.keyStyle = Flat;
        l.keyColors = Dark;
        l.octaveLabels = false;
        l.soundingLabels = false;
    } else if (l.style == Letters) {
        l.noteCorners = 12;
        l.glowIntensity = 15;
        l.noteLabels = true;
        l.lineBrightness = 35;
        l.beams = false;
        l.soundingLabels = false;
    }
    return l;
}

PianoLook PianoLook::read(const QSettings& s, int style) {
    PianoLook l = defaults(style);
    for (const Field& f : kFields) {
        const QVariant v = s.value(path(l.style, f.key));
        if (!v.isValid()) continue;
        if (f.flag) l.*f.flag = v.toBool();
        else if (f.color) l.*f.color = colorFrom(v);
        else {
            bool number = false;
            const int n = v.toInt(&number);
            if (number) l.*f.number = std::clamp(n, f.min, f.max);
        }
    }
    return l;
}

void PianoLook::write(QSettings& s) const {
    const PianoLook usual = defaults(style);
    for (const Field& f : kFields) {
        const QString at = path(style, f.key);
        if (f.flag) {
            if (this->*f.flag == usual.*f.flag) s.remove(at);
            else s.setValue(at, this->*f.flag);
        } else if (f.color) {
            if (this->*f.color == usual.*f.color) s.remove(at);
            else s.setValue(at, (this->*f.color).name());
        } else {
            const int n = std::clamp(this->*f.number, f.min, f.max);
            if (n == usual.*f.number) s.remove(at);
            else s.setValue(at, n);
        }
    }
}

PianoLook PianoLook::fromOldSettings(const QSettings& s) {
    PianoLook l = defaults(Matching);
    l.keyStyle = std::clamp(s.value("piano/keyStyle", l.keyStyle).toInt(), 0, 4);
    l.keyColors = std::clamp(s.value("viewer/keyColors", l.keyColors).toInt(), 0, 1);
    l.whiteKeys = colorFrom(s.value("piano/whiteKeyColor"));
    l.blackKeys = colorFrom(s.value("piano/blackKeyColor"));
    l.keyRoundness = std::clamp(s.value("piano/keyRoundness", l.keyRoundness).toInt(), 0, 200);
    l.keyOpacity = std::clamp(s.value("viewer/keyboardOpacity", l.keyOpacity).toInt(), 30, 100);
    l.keySize = std::clamp(int(std::lround(s.value("viewer/keyboardSize", 56).toInt() * 100.0 / 56)), 40, 250);
    l.pressDepth = std::clamp(s.value("piano/pressDepth", l.pressDepth).toInt(), 0, 200);
    l.releaseMs = std::clamp(s.value("piano/releaseMs", l.releaseMs).toInt(), 40, 600);
    l.keyHold = std::clamp(s.value("piano/keyHold", l.keyHold).toInt(), 0, 1);
    l.motion = std::clamp(s.value("viewer/pianoMotion", l.motion).toInt(), 0, 1);
    l.fallSpeed = std::clamp(s.value("piano/fallSpeed", l.fallSpeed).toInt(), 50, 250);
    const QColor own = colorFrom(s.value("viewer/floaterKeyLight"));
    l.lightColor = own.isValid() ? own : colorFrom(s.value("viewer/keyLight"));
    return l;
}

const PianoLook& PianoLook::current() { return PianoLooks::instance().current(); }

PianoLooks& PianoLooks::instance() {
    static PianoLooks looks;
    return looks;
}

PianoLooks::PianoLooks() {
    m_save.setSingleShot(true);
    m_save.setInterval(250);
    connect(&m_save, &QTimer::timeout, this, &PianoLooks::flush);
    if (qApp) connect(qApp, &QCoreApplication::aboutToQuit, this, &PianoLooks::flush);
    reload();
}

void PianoLooks::reload() {
    m_save.stop();
    QSettings& s = Paths::settings();
    if (!s.value(kMoved).toBool()) {
        PianoLook::fromOldSettings(s).write(s);
        s.setValue(kMoved, true);
        s.sync();
    }
    for (int i = 0; i < PianoLook::kStyles; ++i) {
        m_looks[i] = PianoLook::read(s, i);
        m_unsaved[i] = false;
    }
    m_chosen = std::max(0, PianoLook::styleFrom(s.value(kChosen).toString()));
    emit changed();
}

void PianoLooks::flush() {
    m_save.stop();
    QSettings& s = Paths::settings();
    bool any = false;
    for (int i = 0; i < PianoLook::kStyles; ++i) {
        if (!m_unsaved[i]) continue;
        m_looks[i].write(s);
        m_unsaved[i] = false;
        any = true;
    }
    if (any) s.sync();
}

void PianoLooks::choose(int style) {
    style = std::clamp(style, 0, PianoLook::kStyles - 1);
    if (style == m_chosen) return;
    flush();
    m_chosen = style;
    Paths::settings().setValue(kChosen, PianoLook::styleKey(style));
    Paths::settings().sync();
    emit changed();
}

void PianoLooks::set(const PianoLook& look) {
    const int i = std::clamp(look.style, 0, PianoLook::kStyles - 1);
    if (m_looks[i] == look) return;
    m_looks[i] = look;
    m_unsaved[i] = true;
    m_save.start();
    emit changed();
}

void PianoLooks::reset(int style) { set(PianoLook::defaults(style)); }
