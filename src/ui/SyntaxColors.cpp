#include "SyntaxColors.h"
#include "Theme.h"
#include "core/Paths.h"

#include <algorithm>

using Notation::Syntax;

namespace {
constexpr int kRoles = int(SyntaxRole::Count);

// shhh's original palette: index 0 = dark themes, 1 = White.
const char* const kDash[2][5] = {{"#FF8F87", "#F26B62", "#DB4A41", "#B8352D", "#8F241E"},
                                 {"#F07068", "#DB4B42", "#C0362E", "#9C251E", "#761812"}};
const char* const kBar[2][5] = {{"#CDB4FF", "#AE8BF5", "#8F66E6", "#7248C9", "#5631A3"},
                                {"#A57BEA", "#8A5BDC", "#7040C8", "#5A2DAA", "#431F85"}};
QColor hex(const char* s) { return QColor::fromString(QLatin1StringView(s)); }
} // namespace

SyntaxColors& SyntaxColors::instance() {
    static SyntaxColors s;
    return s;
}

SyntaxColors::SyntaxColors() {
    QSettings& s = Paths::settings();
    s.beginGroup("syntax");
    for (const QString& theme : s.childGroups()) {
        s.beginGroup(theme);
        for (int r = 0; r < kRoles; ++r) {
            const QColor c = QColor::fromString(s.value(key(SyntaxRole(r))).toString());
            if (c.isValid()) m_byTheme[theme][r] = c;
        }
        s.endGroup();
    }
    s.endGroup();
    // Theme switches change the defaults (and which overrides apply).
    connect(&Theme::instance(), &Theme::changed, this, &SyntaxColors::changed);
}

QString SyntaxColors::key(SyntaxRole r) {
    static const char* keys[] = {"note", "chordBracket", "chordNote", "runBracket", "runNote",
                                 "dashLight", "dashDark", "barLight", "barDark", "unsupported", "invalid"};
    return QString::fromLatin1(keys[int(r)]);
}

QString SyntaxColors::name(SyntaxRole r) {
    static const char* names[] = {"Notes", "Chord brackets [ ]", "Chord notes", "Run brackets { }", "Run notes",
                                  "Dashes – single", "Dashes – longest run", "Bar lines – single", "Bar lines – longest run",
                                  "Unsupported text", "Invalid brackets"};
    return QString::fromUtf8(names[int(r)]);   // the names contain an en dash
}

QHash<int, QColor>& SyntaxColors::overrides() { return m_byTheme[Theme::instance().currentId()]; }

const QHash<int, QColor>& SyntaxColors::overrides() const {
    static const QHash<int, QColor> none;
    auto it = m_byTheme.constFind(Theme::instance().currentId());
    return it == m_byTheme.constEnd() ? none : *it;
}

QColor SyntaxColors::defaultColor(SyntaxRole r) const { return defaultFor(r, Theme::p()); }

QHash<int, QColor> SyntaxColors::overridesFor(const QString& themeId) const { return m_byTheme.value(themeId); }

void SyntaxColors::setOverridesFor(const QString& themeId, const QHash<int, QColor>& colors) {
    if (themeId.isEmpty()) return;
    QSettings& s = Paths::settings();
    s.remove(QStringLiteral("syntax/%1").arg(themeId));
    QHash<int, QColor> clean;
    for (auto it = colors.begin(); it != colors.end(); ++it) {
        if (it.key() < 0 || it.key() >= kRoles || !it.value().isValid()) continue;
        QColor c = it.value();
        c.setAlpha(255);
        clean.insert(it.key(), c);
        s.setValue(QStringLiteral("syntax/%1/%2").arg(themeId, key(SyntaxRole(it.key()))), c.name());
    }
    s.sync();
    if (clean.isEmpty()) m_byTheme.remove(themeId);
    else m_byTheme[themeId] = clean;
    emit changed();
}

QColor SyntaxColors::defaultFor(SyntaxRole r, const Palette& t) {
    const int v = t.dark ? 0 : 1;
    switch (r) {
    case SyntaxRole::Note: return t.text;
    case SyntaxRole::ChordBracket: return t.dark ? QColor(0x6E, 0xE7, 0xA0) : QColor(0x17, 0xA0, 0x5A);
    case SyntaxRole::ChordNote: return t.dark ? QColor(0x3F, 0xB7, 0x74) : QColor(0x0E, 0x7A, 0x42);
    case SyntaxRole::RunBracket: return t.dark ? QColor(0xB9, 0xE7, 0x69) : QColor(0x6E, 0x9F, 0x0C);
    case SyntaxRole::RunNote: return t.dark ? QColor(0x86, 0xB8, 0x3E) : QColor(0x4F, 0x76, 0x06);
    case SyntaxRole::DashLight: return hex(kDash[v][0]);
    case SyntaxRole::DashDark: return hex(kDash[v][4]);
    case SyntaxRole::BarLight: return hex(kBar[v][0]);
    case SyntaxRole::BarDark: return hex(kBar[v][4]);
    case SyntaxRole::Unsupported: return t.dark ? QColor(0x4D, 0x50, 0x58) : QColor(0xA8, 0xAA, 0xB0);
    case SyntaxRole::Invalid: return t.danger;
    case SyntaxRole::Count: break;
    }
    return t.text;
}

QColor SyntaxColors::color(SyntaxRole r) const {
    const auto& o = overrides();
    auto it = o.constFind(int(r));
    return it != o.constEnd() ? *it : defaultColor(r);
}

bool SyntaxColors::isCustom(SyntaxRole r) const { return overrides().contains(int(r)); }
bool SyntaxColors::anyCustom() const { return !overrides().isEmpty(); }

void SyntaxColors::save(SyntaxRole r) {
    QSettings& s = Paths::settings();
    const QString path = QStringLiteral("syntax/%1/%2").arg(Theme::instance().currentId(), key(r));
    if (isCustom(r)) s.setValue(path, color(r).name());
    else s.remove(path);
    s.sync();
}

void SyntaxColors::setColor(SyntaxRole r, const QColor& c) {
    if (!c.isValid()) return;
    QColor solid = c;
    solid.setAlpha(255);
    // Picking the default color again simply clears the override.
    if (solid == defaultColor(r)) { reset(r); return; }
    if (isCustom(r) && color(r) == solid) return;
    overrides()[int(r)] = solid;
    save(r);
    emit changed();
}

void SyntaxColors::reset(SyntaxRole r) {
    if (!isCustom(r)) return;
    overrides().remove(int(r));
    save(r);
    emit changed();
}

void SyntaxColors::resetAll() {
    if (!anyCustom()) return;
    overrides().clear();
    Paths::settings().remove(QStringLiteral("syntax/%1").arg(Theme::instance().currentId()));
    Paths::settings().sync();
    emit changed();
}

QColor SyntaxColors::forKind(Syntax k) const {
    // Runs of 1–5: the built-in five shades, unless the user changed either end,
    // in which case the levels blend evenly between the chosen light and dark.
    auto level = [this](Syntax k, Syntax first, SyntaxRole light, SyntaxRole dark, const char* const table[2][5]) {
        const int i = int(k) - int(first);
        if (!isCustom(light) && !isCustom(dark)) return hex(table[Theme::p().dark ? 0 : 1][i]);
        return mix(color(light), color(dark), i / 4.0);
    };
    if (k >= Syntax::Dash1 && k <= Syntax::Dash5) return level(k, Syntax::Dash1, SyntaxRole::DashLight, SyntaxRole::DashDark, kDash);
    if (k >= Syntax::Bar1 && k <= Syntax::Bar5) return level(k, Syntax::Bar1, SyntaxRole::BarLight, SyntaxRole::BarDark, kBar);
    switch (k) {
    case Syntax::SquareDelim: return color(SyntaxRole::ChordBracket);
    case Syntax::SquareNote: return color(SyntaxRole::ChordNote);
    case Syntax::CurlyDelim: return color(SyntaxRole::RunBracket);
    case Syntax::CurlyNote: return color(SyntaxRole::RunNote);
    case Syntax::Unknown: return color(SyntaxRole::Unsupported);
    case Syntax::Invalid: return color(SyntaxRole::Invalid);
    default: return color(SyntaxRole::Note);
    }
}

QColor SyntaxColors::played(const QColor& c, double amount) const {
    // Toward the theme's muted text color: clearly "done", still readable, hue kept.
    return mix(c, Theme::p().text3, 0.62 * std::clamp(amount, 0.0, 1.0));
}
