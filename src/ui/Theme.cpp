#include "Theme.h"
#include "core/Extensions.h"
#include "core/Paths.h"
#include "ui/components/Feedback.h"
#include "Glass.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTableView>
#include "SyntaxColors.h"
#include <QStyleFactory>
#include <QWidget>
#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

namespace {
QColor H(const char* s) { return QColor::fromString(QLatin1StringView(s)); }

Palette midnight() {
    Palette p;
    p.id = "midnight"; p.name = "Midnight"; p.blurb = "Graphite surfaces, soft contrast"; p.dark = true;
    p.bg = H("#09090B"); p.sheet = H("#0F1012"); p.panel = H("#141518"); p.raised = H("#1A1B1F"); p.hover = H("#202226");
    p.border = H("#1D1F23"); p.borderStrong = H("#2A2D32"); p.borderHover = H("#3A3D44");
    p.text = H("#ECEDEF"); p.text2 = H("#A1A4AB"); p.text3 = H("#868991");
    p.accent = H("#F5F5F6"); p.onAccent = H("#0B0C0E");
    p.success = H("#7DD3A0"); p.warning = H("#F0B866"); p.danger = H("#F07A72"); p.info = H("#7EB6F2");
    p.menu = H("#16171B"); p.edgeLight = 0.045;
    p.pianoKeys = H("#6FAEF5");
    return p;
}
Palette onyx() {
    Palette p;
    p.id = "onyx"; p.name = "Onyx"; p.blurb = "True black, monochrome"; p.dark = true;
    p.bg = H("#000000"); p.sheet = H("#070707"); p.panel = H("#0D0D0D"); p.raised = H("#151515"); p.hover = H("#1C1C1C");
    p.border = H("#191919"); p.borderStrong = H("#262626"); p.borderHover = H("#383838");
    p.text = H("#FAFAFA"); p.text2 = H("#A3A3A3"); p.text3 = H("#828282");
    p.accent = H("#FFFFFF"); p.onAccent = H("#000000");
    p.success = H("#D9D9D9"); p.warning = H("#B3B3B3"); p.danger = H("#E8837B"); p.info = H("#C4C4C4");
    p.menu = H("#101010"); p.edgeLight = 0.05;
    p.pianoKeys = H("#8CA9D4");
    return p;
}
Palette white() {
    Palette p;
    p.id = "white"; p.name = "White"; p.blurb = "Bright, paper-clean"; p.dark = false;
    p.bg = H("#F3F3F4"); p.sheet = H("#FFFFFF"); p.panel = H("#FBFBFB"); p.raised = H("#F1F1F3"); p.hover = H("#EAEAED");
    p.border = H("#E7E7EA"); p.borderStrong = H("#D8D8DD"); p.borderHover = H("#C2C2C9");
    p.text = H("#111113"); p.text2 = H("#54565D"); p.text3 = H("#6A6C73");
    p.accent = H("#111113"); p.onAccent = H("#FFFFFF");
    p.success = H("#176C40"); p.warning = H("#85540E"); p.danger = H("#AA332D"); p.info = H("#2A5CB1");
    p.menu = H("#FFFFFF"); p.edgeLight = 0.0;
    p.pianoKeys = H("#2F6FD6");
    return p;
}

QString themesFile() { return QDir(Paths::dataDir()).filePath(QStringLiteral("themes.json")); }

Palette fromJson(const QJsonObject& o, const QString& source) {
    Palette p = o.value("dark").toBool(true) ? midnight() : white();
    p.selection = QColor();
    p.id = o.value("id").toString();
    p.name = o.value("name").toString().simplified().left(40);
    p.blurb = source == QLatin1String("custom") ? QStringLiteral("Your theme") : QStringLiteral("From an extension");
    p.dark = o.value("dark").toBool(true);
    p.source = source;
    const QJsonObject colors = o.value("colors").toObject();
    for (const ThemeToken& t : Theme::tokens()) {
        const QColor c = QColor::fromString(colors.value(QLatin1String(t.key)).toString());
        if (c.isValid()) p.*(t.member) = c;
    }
    p.menu = QColor::fromString(colors.value("menu").toString()).isValid() ? QColor::fromString(colors.value("menu").toString()) : p.menu;
    if (!colors.contains("pianoKeys")) p.pianoKeys = QColor();
    const QJsonObject ui = o.value("interface").toObject();
    p.radius = std::clamp(ui.value("radius").toDouble(1.0), 0.4, 1.6);
    p.edgeLight = ui.contains("edgeLight") ? std::clamp(ui.value("edgeLight").toDouble(), 0.0, 0.12) : -1;
    return Theme::finish(p);
}

QJsonObject colorsJson(const Palette& p) {
    QJsonObject colors;
    for (const ThemeToken& t : Theme::tokens()) colors[QLatin1String(t.key)] = (p.*(t.member)).name();
    return colors;
}

QJsonObject interfaceJson(const Palette& p) {
    return QJsonObject{{"radius", std::round(p.radius * 100) / 100}, {"edgeLight", std::round(p.edgeLight * 1000) / 1000}};
}

QJsonObject toJson(const Palette& p) {
    return QJsonObject{{"id", p.id}, {"name", p.name}, {"dark", p.dark}, {"colors", colorsJson(p)}, {"interface", interfaceJson(p)}};
}

struct Status { const char* name; QColor Palette::* color; };
constexpr Status kStatus[] = {{"Success", &Palette::success}, {"Warning", &Palette::warning}, {"Danger", &Palette::danger}, {"Info", &Palette::info}};

double statusContrast(const Palette& p, const QColor& c) {
    return std::min(Theme::contrast(c, p.panel), Theme::contrast(c, mix(p.panel, c, p.dark ? 0.14 : 0.12)));
}

double luminance(const QColor& c) {
    auto ch = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * ch(c.redF()) + 0.7152 * ch(c.greenF()) + 0.0722 * ch(c.blueF());
}

QString px(double v) { return QStringLiteral("%1px").arg(int(std::lround(v))); }

QString buildStyleSheet() {
    QString s = QStringLiteral(R"(
#Root { background: transparent; }
QLabel { color: %TEXT%; background: transparent; }
QLabel[tone="2"] { color: %TEXT2%; }
QLabel[tone="3"] { color: %TEXT3%; }
QToolTip { background: %RAISED%; color: %TEXT%; border: 1px solid %BSTRONG%; border-radius: %R_TIP%; padding: 1px 5px; font-size: 11px; }
QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: none; }
QScrollBar:vertical { background: transparent; width: 12px; margin: 10px 3px 10px 3px; }
QScrollBar::handle:vertical { background: %BSTRONG%; border-radius: 3px; min-height: 36px; }
QScrollBar::handle:vertical:hover { background: %BHOVER%; }
QScrollBar:horizontal { background: transparent; height: 12px; margin: 3px 10px 3px 10px; }
QScrollBar::handle:horizontal { background: %BSTRONG%; border-radius: 3px; min-width: 36px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; background: none; border: none; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }
QLineEdit, QPlainTextEdit {
  background: %FIELD%; color: %TEXT%; border: 1px solid %BSTRONG%; border-radius: %R_FIELD%;
  padding: 0 10px; selection-background-color: %SEL%; selection-color: %TEXT%;
}
QLineEdit { min-height: 32px; }
QPlainTextEdit { padding: 6px 8px; background: %PANEL%; }
QLineEdit:hover, QPlainTextEdit:hover { border-color: %BHOVER%; }
QLineEdit:focus { border-color: %FOCUS%; background: %FIELDON%; }
QPlainTextEdit:focus { border-color: %FOCUS%; background: %RAISED%; }
QLineEdit[invalid="true"] { border-color: %DANGER%; }
QSpinBox { background: %FIELD%; color: %TEXT%; border: 1px solid %BSTRONG%; border-radius: %R_FIELD%;
  padding: 0 6px; min-height: 30px; selection-background-color: %SEL%; selection-color: %TEXT%; }
QSpinBox:hover { border-color: %BHOVER%; }
QSpinBox:focus { border-color: %FOCUS%; background: %FIELDON%; }
QSpinBox::up-button, QSpinBox::down-button { width: 0; border: none; }
QLineEdit:read-only, QLineEdit:read-only:hover { background: transparent; border-color: transparent; padding-left: 0; }
QPlainTextEdit[viewer="true"] { background: %PANEL%; }
QPlainTextEdit[bare="true"], QPlainTextEdit[bare="true"]:hover, QPlainTextEdit[bare="true"]:focus { background: transparent; border: none; padding: 0; }
QLineEdit#Bare, QLineEdit#Bare:hover, QLineEdit#Bare:focus { background: transparent; border: none; padding: 0; min-height: 0; }
#SearchBox { background: %FIELD%; border: 1px solid %BORDER%; border-radius: %R_FIELD%; }
#SearchBox:hover { border-color: %BSTRONG%; }
#SearchBox[focused="true"] { border-color: %FOCUS%; background: %FIELDON%; }
QTableWidget { background: transparent; border: none; color: %TEXT%; gridline-color: %BORDER%;
  selection-background-color: %HOVER%; selection-color: %TEXT%; outline: 0; }
QTableWidget::item { padding: 0 10px; border-bottom: 1px solid %BORDER%; }
QTableWidget::item:selected { background: %HOVER%; }
QTableWidget QLineEdit { min-height: 0; border-radius: %R_CELL%; padding: 0 6px; }
QHeaderView, QHeaderView::section { background: transparent; color: %TEXT3%; border: none;
  border-bottom: 1px solid %BORDER%; padding: 0 10px; font-size: 11px; font-weight: 600; }
QTableCornerButton::section { background: transparent; border: none; }
QMenu { background: %MENU%; border: 1px solid %BSTRONG%; border-radius: %R_MENU%; padding: 4px; menu-scrollable: 1; }
QMenu::scroller { height: 18px; background: transparent; }
QMenu::item { background: transparent; color: %TEXT%; padding: 4px 18px 5px 7px; border-radius: %R_MENUROW%; margin: 0; }
QMenu::item:selected { background: %HOVER%; color: %TEXT%; }
QMenu::item:disabled { color: %TEXT3%; background: transparent; }
QMenu::icon { padding-left: 6px; }
QMenu::separator { height: 1px; background: %BORDER%; margin: 4px 3px; }
Menu[compact="false"]::right-arrow { width: 12px; height: 12px; }
QMenu[compact="true"], #compactWindow QLineEdit QMenu { border-radius: 10px; padding: 5px; }
QMenu[compact="true"]::item, #compactWindow QLineEdit QMenu::item { color: %TEXT2%; padding: 7px 24px 7px 8px; border-radius: 6px; margin: 1px 0; }
QMenu[compact="true"]::item:selected, #compactWindow QLineEdit QMenu::item:selected { background: %HOVER%; color: %TEXT%; }
QMenu[compact="true"]::item:disabled, #compactWindow QLineEdit QMenu::item:disabled { color: %TEXT3%; background: transparent; }
QMenu[compact="true"]::icon, #compactWindow QLineEdit QMenu::icon { padding-left: 8px; }
QMenu[compact="true"]::separator, #compactWindow QLineEdit QMenu::separator { margin: 5px 4px; }
Menu { background: transparent; border: 1px solid transparent; }
#compactWindow QLineEdit, #compactWindow QPlainTextEdit, #compactWindow QSpinBox { border-radius: 7px; }
#compactWindow QDialog QLineEdit, #compactWindow QDialog QPlainTextEdit, #compactWindow QDialog QSpinBox { border-radius: %R_FIELD%; }
#compactWindow #SearchBox { border-radius: 8px; }
#compactWindow QToolTip { border-radius: 5px; padding: 2px 6px; font-size: 12px; }
QDialog, QMessageBox { background: %DIALOGBG%; }
QMessageBox QLabel { color: %TEXT%; }
QDialog QPushButton, QMessageBox QPushButton {
  background: %RAISED%; color: %TEXT%; border: 1px solid %BSTRONG%; border-radius: %R_BUTTON%; padding: 6px 14px; min-width: 72px;
}
QDialog QPushButton:hover, QMessageBox QPushButton:hover { background: %HOVER%; border-color: %BHOVER%; }
QDialog QPushButton:default, QMessageBox QPushButton:default { background: %ACCENT%; color: %ONACCENT%; border-color: %ACCENT%; }
)");
    static const QList<QPair<const char*, const char*>> tokens = {
        {"%TEXT%", "window-text"}, {"%TEXT2%", "highlighted-text"}, {"%TEXT3%", "placeholder-text"}, {"%RAISED%", "alternate-base"},
        {"%PANEL%", "base"}, {"%FIELD%", "shadow"}, {"%FIELDON%", "link-visited"}, {"%HOVER%", "light"}, {"%BORDER%", "dark"},
        {"%BSTRONG%", "mid"}, {"%BHOVER%", "midlight"}, {"%MENU%", "tooltip-base"}, {"%DIALOGBG%", "tooltip-text"}, {"%ACCENT%", "link"},
        {"%ONACCENT%", "button-text"}, {"%SEL%", "highlight"}, {"%FOCUS%", "accent"}, {"%DANGER%", "bright-text"},
    };
    for (const auto& [k, role] : tokens) s.replace(QLatin1String(k), QStringLiteral("palette(%1)").arg(QLatin1String(role)));
    static const QList<QPair<const char*, double>> shapes = {
        {"%R_TIP%", Corner::Tip}, {"%R_FIELD%", Corner::Field}, {"%R_CELL%", Corner::Tag}, {"%R_MENU%", Corner::Menu},
        {"%R_MENUROW%", Corner::MenuRow}, {"%R_BUTTON%", Corner::Button},
    };
    for (const auto& [k, radius] : shapes) s.replace(QLatin1String(k), px(radius));
    return s;
}

QPalette roles(const Palette& p, bool glass) {
    auto solid = [](QColor c) { c.setAlpha(255); return c; };
    const QColor none(0, 0, 0, 0);
    QPalette pal;
    for (const auto r : {QPalette::WindowText, QPalette::Text}) pal.setColor(r, solid(p.text));
    pal.setColor(QPalette::Window, solid(p.bg));
    pal.setColor(QPalette::Button, solid(p.raised));
    pal.setColor(QPalette::HighlightedText, solid(p.text2));
    pal.setColor(QPalette::PlaceholderText, solid(p.text3));
    pal.setColor(QPalette::AlternateBase, solid(p.raised));
    pal.setColor(QPalette::Base, solid(p.panel));
    pal.setColor(QPalette::Shadow, glass ? Glass::instance().tint(p.panel, Glass::Layer::Control) : solid(fieldColor(p)));
    pal.setColor(QPalette::LinkVisited, glass ? Glass::instance().tint(p.raised, Glass::Layer::Control) : solid(fieldColor(p)));
    pal.setColor(QPalette::Light, solid(p.hover));
    pal.setColor(QPalette::Dark, p.border);
    pal.setColor(QPalette::Mid, p.borderStrong);
    pal.setColor(QPalette::Midlight, p.borderHover);
    pal.setColor(QPalette::ToolTipBase, solid(p.menu));
    pal.setColor(QPalette::ToolTipText, glass ? none : solid(p.sheet));
    pal.setColor(QPalette::Link, solid(p.accent));
    pal.setColor(QPalette::ButtonText, solid(p.onAccent));
    pal.setColor(QPalette::Highlight, solid(p.selection));
    pal.setColor(QPalette::Accent, withAlpha(p.accent, 0.55));
    pal.setColor(QPalette::BrightText, solid(p.danger));
    return pal;
}

bool colored(const QWidget* w) {
    return qobject_cast<const QLabel*>(w) || qobject_cast<const QLineEdit*>(w) || qobject_cast<const QScrollBar*>(w) || qobject_cast<const QAbstractSpinBox*>(w)
           || qobject_cast<const QPlainTextEdit*>(w) || qobject_cast<const QTableView*>(w) || qobject_cast<const QHeaderView*>(w) || qobject_cast<const QMenu*>(w)
           || qobject_cast<const QDialog*>(w) || qobject_cast<const QPushButton*>(w) || w->objectName() == QLatin1String("SearchBox");
}

const QString kCorners = QStringLiteral("/*corners*/");
}

QColor mix(const QColor& a, const QColor& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t), float(a.alphaF() + (b.alphaF() - a.alphaF()) * t));
}

QColor withAlpha(QColor c, double a) {
    c.setAlphaF(float(std::clamp(a, 0.0, 1.0)));
    return c;
}

QColor readableOn(const QColor& fill) {
    return 0.299 * fill.redF() + 0.587 * fill.greenF() + 0.114 * fill.blueF() > 0.5 ? QColor(0x10, 0x10, 0x12) : QColor(0xFA, 0xFA, 0xFA);
}

QColor fieldColor(const Palette& p) { return p.dark ? mix(p.panel, p.bg, 0.6) : p.sheet; }

QFont uiFont(int px, QFont::Weight weight, bool display, double spacing) {
    static const QStringList text = {"Inter", "Segoe UI Variable Text", "Segoe UI", "Arial"};
    static const QStringList disp = {"Inter Display", "Inter", "Segoe UI Variable Display", "Segoe UI", "Arial"};
    QFont f;
    f.setFamilies(display ? disp : text);
    f.setPixelSize(px);
    f.setWeight(weight);
    if (spacing != 0.0)
        f.setLetterSpacing(QFont::AbsoluteSpacing, spacing);
    f.setStyleStrategy(QFont::PreferAntialias);
    return f;
}

Theme& Theme::instance() {
    static Theme t;
    return t;
}

const QVector<ThemeToken>& Theme::tokens() {
    static const QVector<ThemeToken> t = {
        {"accent", "Accent", "Accent and text", &Palette::accent,
         "Primary buttons, focus rings, active icons, the logo. Text on it is picked automatically."},
        {"text", "Primary text", "Accent and text", &Palette::text, "Titles, values and most labels."},
        {"text2", "Secondary text", "Accent and text", &Palette::text2, "Descriptions, sidebar items and supporting labels."},
        {"text3", "Muted text", "Accent and text", &Palette::text3, "Hints, placeholders and section captions.", true},
        {"sheet", "Main background", "Surfaces", &Palette::sheet, "The workspace behind every page."},
        {"panel", "Cards and panels", "Surfaces", &Palette::panel, "Cards, panels and text fields."},
        {"bg", "Sidebar and title bar", "Surfaces", &Palette::bg, "The window's frame: top bar, sidebar and window caption."},
        {"menu", "Menus and notifications", "Surfaces", &Palette::menu, "Popup menus, tooltips' surroundings and toasts.", true},
        {"raised", "Buttons and fields", "States", &Palette::raised, "Secondary buttons, the active sidebar item, chips and focused fields."},
        {"hover", "Hover", "States", &Palette::hover, "What a row, button or menu item turns to under the pointer."},
        {"selection", "Selection", "States", &Palette::selection, "Selected text and selected rows.", true},
        {"border", "Borders", "Borders", &Palette::border, "Hairlines between areas and around cards."},
        {"borderStrong", "Control borders", "Borders", &Palette::borderStrong,
         "Outlines of buttons, fields, dropdowns and scroll bars. Their hover color follows from it.", true},
        {"success", "Success", "Status colors", &Palette::success, "Saved, playing, done.", true},
        {"warning", "Warning", "Status colors", &Palette::warning, "Paused, needs attention.", true},
        {"danger", "Danger", "Status colors", &Palette::danger, "Errors and destructive actions such as Delete.", true},
        {"info", "Info", "Status colors", &Palette::info, "Information and scheduled states.", true},
        {"pianoKeys", "Sounding piano keys", "Piano", &Palette::pianoKeys,
         "The light on a piano key while it sounds, on the Visual Viewer's piano and the Piano floater. Settings can override it."},
    };
    return t;
}

Palette Theme::finish(Palette p) {
    if (!p.selection.isValid()) p.selection = mix(p.sheet, p.accent, p.dark ? 0.24 : 0.16);
    if (!p.menu.isValid()) p.menu = p.panel;
    if (!p.pianoKeys.isValid()) p.pianoKeys = p.accent;
    p.borderHover = mix(p.borderStrong, p.text, 0.18);
    const QColor dark(0x0B, 0x0C, 0x0E), light(0xFF, 0xFF, 0xFF);
    p.onAccent = contrast(p.accent, dark) >= contrast(p.accent, light) ? dark : light;
    if (p.edgeLight < 0) p.edgeLight = p.dark ? 0.045 : 0.0;
    p.edgeLight = std::clamp(p.edgeLight, 0.0, 0.12);
    p.radius = std::clamp(p.radius, 0.4, 1.6);
    return p;
}

double Theme::contrast(const QColor& a, const QColor& b) {
    const double la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

QVector<Theme::ContrastIssue> Theme::contrastIssues(const Palette& p) {
    QVector<ContrastIssue> out;
    auto check = [&](const QString& what, const QColor& fg, const QColor& bg, double needed) {
        const double r = contrast(fg, bg);
        if (r < needed) out.push_back({what, r, needed});
    };
    check(QStringLiteral("Primary text on the main background"), p.text, p.sheet, 4.5);
    check(QStringLiteral("Primary text on cards"), p.text, p.panel, 4.5);
    check(QStringLiteral("Secondary text on cards"), p.text2, p.panel, 4.5);
    check(QStringLiteral("Muted text on cards"), p.text3, p.panel, 4.5);
    check(QStringLiteral("Sidebar text"), p.text2, p.bg, 4.5);
    check(QStringLiteral("Text on buttons"), p.text, p.raised, 4.5);
    check(QStringLiteral("Accent on the main background"), p.accent, p.sheet, 3.0);
    check(QStringLiteral("Text on the accent"), p.onAccent, p.accent, 4.5);
    check(QStringLiteral("Selected text"), p.text, p.selection, 3.0);
    for (const Status& s : kStatus)
        if (const double r = statusContrast(p, p.*(s.color)); r < 4.5) out.push_back({QStringLiteral("%1 text on cards").arg(QLatin1String(s.name)), r, 4.5});
    return out;
}

Palette Theme::fixContrast(Palette p) {
    const QColor away = p.dark ? QColor(Qt::white) : QColor(Qt::black);
    auto lift = [&](QColor& fg, const QVector<QColor>& bgs, double needed) {
        for (int i = 0; i < 40; ++i) {
            bool ok = true;
            for (const QColor& bg : bgs) ok &= contrast(fg, bg) >= needed;
            if (ok) return;
            fg = mix(fg, away, 0.08);
        }
    };
    lift(p.text, {p.sheet, p.panel, p.raised, p.selection}, 4.5);
    lift(p.text2, {p.panel, p.bg}, 4.5);
    lift(p.text3, {p.panel}, 4.5);
    lift(p.accent, {p.sheet}, 3.0);
    for (const Status& s : kStatus)
        for (int i = 0; i < 40 && statusContrast(p, p.*(s.color)) < 4.5; ++i) p.*(s.color) = mix(p.*(s.color), away, 0.08);
    for (int i = 0; i < 20 && contrast(p.text, p.selection) < 3.0; ++i) p.selection = mix(p.selection, p.sheet, 0.12);
    return finish(p);
}

Theme::Theme() {
    m_builtin = {white(), onyx(), midnight()};
    for (Palette& p : m_builtin) { p.source = QStringLiteral("builtin"); p = finish(p); }
    reloadCustom();
    const QString saved = Paths::settings().value("appearance/theme", kDefault).toString();
    setCurrent(*find(kDefault));
    if (const Palette* t = find(saved)) setCurrent(*t);
    m_motion = Paths::settings().value("appearance/motion", true).toBool();
    connect(&Extensions::instance(), &Extensions::changed, this, [this] { reloadCustom(); });
}

const Palette* Theme::find(const QString& id) const {
    for (const auto& t : m_themes)
        if (t.id == id) return &t;
    return nullptr;
}

void Theme::rebuildList() {
    m_themes = m_builtin + m_custom;
    const QJsonArray ext = Extensions::instance().themes();
    for (const QJsonValue& v : ext) {
        QJsonObject o = v.toObject();
        const QString extId = o.value("extension").toString();
        o["id"] = QStringLiteral("ext-%1-%2").arg(extId, o.value("name").toString().toLower().replace(' ', '-'));
        m_themes << fromJson(o, QStringLiteral("extension:") + extId);
    }
}

void Theme::reloadCustom() {
    m_custom.clear();
    QFile f(themesFile());
    if (f.open(QIODevice::ReadOnly)) {
        for (const QJsonValue& v : QJsonDocument::fromJson(f.readAll()).array()) {
            Palette p = fromJson(v.toObject(), QStringLiteral("custom"));
            if (!p.id.startsWith(QLatin1String("custom-")) || p.name.isEmpty()) continue;
            m_custom << p;
        }
    }
    rebuildList();
    if (!m_current.id.isEmpty()) {
        const Palette* still = find(m_current.id);
        setCurrent(still ? *still : *find(kDefault));
        apply();
    }
    emit changed();
}

bool Theme::saveCustomFile() const {
    QJsonArray arr;
    for (const Palette& p : m_custom) arr.append(toJson(p));
    QSaveFile f(themesFile());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    return f.commit();
}

QString Theme::uniqueName(const QString& base) const {
    auto taken = [this](const QString& n) {
        for (const auto& t : m_themes) if (t.name.compare(n, Qt::CaseInsensitive) == 0) return true;
        return false;
    };
    const QString stem = base.simplified().isEmpty() ? QStringLiteral("My theme") : base.simplified().left(34);
    QString name = stem;
    for (int n = 2; taken(name); ++n) name = QStringLiteral("%1 %2").arg(stem).arg(n);
    return name;
}

QString Theme::saveCustom(Palette p, QString* error) {
    p.name = p.name.simplified().left(40);
    if (p.name.isEmpty()) { if (error) *error = QStringLiteral("Give the theme a name"); return {}; }
    for (const auto& t : m_themes)
        if (t.id != p.id && t.name.compare(p.name, Qt::CaseInsensitive) == 0) {
            if (error) *error = QStringLiteral("There's already a theme called “%1”").arg(p.name);
            return {};
        }
    p.source = QStringLiteral("custom");
    p.blurb = QStringLiteral("Your theme");
    p = finish(p);
    bool updated = false;
    if (p.id.startsWith(QLatin1String("custom-"))) {
        for (Palette& c : m_custom) if (c.id == p.id) { c = p; updated = true; }
    }
    if (!updated) {
        p.id = QStringLiteral("custom-") + QUuid::createUuid().toString(QUuid::Id128).left(8);
        m_custom << p;
    }
    if (!saveCustomFile()) { if (error) *error = QStringLiteral("Couldn't save themes.json"); return {}; }
    rebuildList();
    if (m_current.id == p.id) { setCurrent(p); apply(); }
    emit changed();
    return p.id;
}

QString Theme::duplicate(const QString& id, const QString& name) {
    const Palette* src = find(id);
    if (!src) return {};
    Palette p = *src;
    p.id.clear();
    p.name = uniqueName(name.isEmpty() ? src->name + QStringLiteral(" copy") : name);
    const QString copy = saveCustom(p);
    if (!copy.isEmpty()) Glass::instance().copyTo(id, copy);
    return copy;
}

bool Theme::rename(const QString& id, const QString& name, QString* error) {
    for (const Palette& c : m_custom)
        if (c.id == id) {
            Palette p = c;
            p.name = name;
            return !saveCustom(p, error).isEmpty();
        }
    if (error) *error = QStringLiteral("Only your own themes can be renamed");
    return false;
}

QByteArray Theme::toFile(const Palette& p, const QHash<int, QColor>& noteColors, const QJsonObject& glass) {
    QJsonObject notes;
    for (auto it = noteColors.begin(); it != noteColors.end(); ++it)
        if (it.key() >= 0 && it.key() < int(SyntaxRole::Count) && it.value().isValid())
            notes[SyntaxColors::key(SyntaxRole(it.key()))] = it.value().name();
    QJsonObject o{{"format", QLatin1String(kFileFormat)}, {"version", kFileVersion}, {"app", "shhh"},
                  {"name", p.name}, {"dark", p.dark}, {"colors", colorsJson(p)}, {"interface", interfaceJson(p)},
                  {"noteColors", notes}};
    if (!glass.isEmpty()) o["glass"] = glass;
    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

std::optional<ThemeFile> Theme::fromFile(const QByteArray& data, QString* error) {
    auto fail = [error](const QString& why) -> std::optional<ThemeFile> { if (error) *error = why; return std::nullopt; };
    if (data.size() > kMaxFileBytes) return fail(QStringLiteral("The file is too large to be a theme"));
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return fail(QStringLiteral("It isn't a theme file (it can't be read as JSON)"));
    const QJsonObject o = doc.object();
    if (o.value("format").toString() != QLatin1String(kFileFormat)) return fail(QStringLiteral("It isn't a shhh theme file"));
    const int version = o.value("version").toInt(0);
    if (version < 1) return fail(QStringLiteral("The theme file has no version"));
    if (version > kFileVersion) return fail(QStringLiteral("It was made by a newer shhh (theme format %1): update shhh to import it").arg(version));
    if (o.value("name").toString().simplified().isEmpty()) return fail(QStringLiteral("The theme has no name"));
    if (o.contains("dark") && !o.value("dark").isBool()) return fail(QStringLiteral("“dark” must be true or false"));
    if (o.contains("glass") && !o.value("glass").isObject()) return fail(QStringLiteral("“glass” must be a group of settings"));
    const QJsonObject colors = o.value("colors").toObject();
    int known = 0;
    for (const ThemeToken& t : tokens()) {
        const QJsonValue v = colors.value(QLatin1String(t.key));
        if (v.isUndefined()) continue;
        const QColor c = QColor::fromString(v.toString());
        if (!v.isString() || !c.isValid()) return fail(QStringLiteral("The color “%1” isn't a valid color").arg(QLatin1String(t.key)));
        ++known;
    }
    if (known < 5) return fail(QStringLiteral("The file doesn't contain a theme's colors"));
    const QJsonObject ui = o.value("interface").toObject();
    for (const char* k : {"radius", "edgeLight"})
        if (ui.contains(QLatin1String(k)) && !ui.value(QLatin1String(k)).isDouble())
            return fail(QStringLiteral("“%1” must be a number").arg(QLatin1String(k)));
    ThemeFile f;
    QJsonObject entry = o;
    entry["id"] = QString();
    f.palette = fromJson(entry, QStringLiteral("custom"));
    const QJsonObject notes = o.value("noteColors").toObject();
    for (int r = 0; r < int(SyntaxRole::Count); ++r) {
        const QJsonValue v = notes.value(SyntaxColors::key(SyntaxRole(r)));
        if (v.isUndefined()) continue;
        const QColor c = QColor::fromString(v.toString());
        if (!c.isValid()) return fail(QStringLiteral("The note color “%1” isn't a valid color").arg(SyntaxColors::key(SyntaxRole(r))));
        f.noteColors.insert(r, c);
    }
    f.glass = o.value("glass").toObject();
    return f;
}

void Theme::preview(const Palette& p, bool moving) {
    if (!m_previewing) { m_savedId = m_current.id; m_previewing = true; }
    Palette shown = finish(p);
    shown.id = m_savedId;
    setCurrent(shown);
    restyle(moving);
    if (!moving) emit changed();
}

void Theme::endPreview() {
    if (!m_previewing) return;
    m_previewing = false;
    const Palette* t = find(m_savedId);
    setCurrent(t ? *t : *find(kDefault));
    apply();
    emit changed();
}

bool Theme::removeCustom(const QString& id) {
    const auto before = m_custom.size();
    m_custom.erase(std::remove_if(m_custom.begin(), m_custom.end(), [&](const Palette& p) { return p.id == id; }), m_custom.end());
    if (m_custom.size() == before) return false;
    saveCustomFile();
    rebuildList();
    if (m_current.id == id) {
        setCurrent(*find(kDefault));
        Paths::settings().setValue("appearance/theme", m_current.id);
        Glass::instance().followTheme(m_current.id);
        apply();
    }
    Glass::instance().forget(id);
    emit changed();
    return true;
}

void Theme::setTheme(const QString& id) {
    if (m_previewing) {
        m_previewing = false;
        if (const Palette* t = find(m_savedId)) setCurrent(*t);
        if (id == m_current.id) { Glass::instance().followTheme(id); apply(); emit changed(); return; }
    }
    if (id == m_current.id)
        return;
    const Palette* t = find(id);
    if (!t) return;
    emit aboutToChange();
    setCurrent(*t);
    Paths::settings().setValue("appearance/theme", id);
    Glass::instance().followTheme(id);
    apply();
    emit changed();
}

void Theme::setMotion(bool on) {
    m_motion = on;
    Paths::settings().setValue("appearance/motion", on);
}

void Theme::syncEffective() {
    m_effective = m_current;
    if (qApp && Glass::instance().active()) m_effective = Glass::instance().adjust(m_current);
}

void Theme::glassChanged(bool restyle) {
    syncEffective();
    if (restyle) { apply(); emit changed(); return; }
    for (QWidget* w : QApplication::topLevelWidgets())
        if (w->isVisible()) w->update();
}

void Theme::apply() {
    QCoreApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
    restyle(false);
}

void Theme::restyle(bool moving) {
    auto* app = qApp;
    if (!app) return;
    static bool started = false;
    if (!started) {
        started = true;
        connect(&Glass::instance(), &Glass::changed, this, &Theme::glassChanged);
        m_idle.setSingleShot(true);
        connect(&m_idle, &QTimer::timeout, this, [this] {
            QElapsedTimer spent;
            spent.start();
            while (!m_queue.isEmpty() && spent.elapsed() < 4)
                if (QWidget* w = m_queue.takeLast(); w && m_stale.contains(w)) dress(w);
            if (m_queue.isEmpty()) m_stale.clear();
            else m_idle.start(10);
        });
        app->installEventFilter(this);
    }
    syncEffective();
    if (!moving) Glass::instance().styled();
    app->setPalette(roles(m_effective, Glass::instance().active()));
    static const QString sheet = buildStyleSheet();
    if (app->styleSheet() != sheet) app->setStyleSheet(sheet);
    TooltipKeeper::install();
    if (!moving) { m_stale.clear(); m_queue.clear(); }
    for (QWidget* w : QApplication::allWidgets()) {
        const bool seen = w->isVisible();
        if (seen) w->update();
        if (!w->testAttribute(Qt::WA_WState_Polished) || !colored(w)) continue;
        if (seen) dress(w, moving);
        else if (!moving) { m_stale.insert(w); m_queue << w; }
    }
    m_settled = !moving;
    if (!m_queue.isEmpty()) m_idle.start(300);
}

void Theme::dress(QWidget* w, bool moving) {
    m_stale.remove(w);
    static const char* const kFirstFont = "_q_styleSheetWidgetFont";
    if (const QVariant first = w->property(kFirstFont); first.isValid() && w->testAttribute(Qt::WA_SetFont) && first.value<QFont>() != w->font())
        w->setProperty(kFirstFont, w->font());
    if (!moving && corners(w)) return;
    w->style()->polish(w);
}

bool Theme::corners(QWidget* w) {
    const QString own = w->styleSheet();
    if (!own.isEmpty() && !own.startsWith(kCorners)) return false;
    QString want;
    if (const double r = m_effective.radius; std::abs(r - 1.0) > 0.004) {
        auto rule = [r](const char* what, double radius) { return QStringLiteral("%1 { border-radius: %2; }").arg(QLatin1String(what), px(std::max(0.0, radius * r))); };
        if (qobject_cast<QLineEdit*>(w)) {
            if (w->objectName() == QLatin1String("Bare") || qobject_cast<QAbstractSpinBox*>(w->parentWidget())) return false;
            const QWidget* in = w->parentWidget() ? w->parentWidget()->parentWidget() : nullptr;
            want = rule("QLineEdit", qobject_cast<const QTableView*>(in) ? cornerFor(w, Corner::Tag, 4) : cornerFor(w, Corner::Field, 7));
        } else if (qobject_cast<QAbstractSpinBox*>(w)) want = rule("QSpinBox", cornerFor(w, Corner::Field, 7));
        else if (qobject_cast<QPlainTextEdit*>(w)) want = w->property("bare").toBool() ? QString() : rule("QPlainTextEdit", cornerFor(w, Corner::Field, 7));
        else if (qobject_cast<QScrollBar*>(w)) want = rule("QScrollBar::handle", 3);
        else if (qobject_cast<QMenu*>(w)) want = rule("QMenu", cornerFor(w, Corner::Menu, 10)) + rule("QMenu::item", cornerFor(w, Corner::MenuRow, 6));
        else if (qobject_cast<QPushButton*>(w) && qobject_cast<QDialog*>(w->window())) want = rule("QPushButton", Corner::Button);
        else if (w->objectName() == QLatin1String("SearchBox")) want = rule("#SearchBox", cornerFor(w, Corner::Field, 8));
        if (!want.isEmpty()) want.prepend(kCorners);
    }
    if (want == own) return false;
    w->setStyleSheet(want);
    return true;
}

bool Theme::eventFilter(QObject* o, QEvent* e) {
    if (e->type() == QEvent::Show) {
        if (!m_stale.isEmpty() && o->isWidgetType() && m_stale.contains(o)) dress(static_cast<QWidget*>(o));
    } else if (e->type() == QEvent::Polish) {
        if (o->isWidgetType() && colored(static_cast<QWidget*>(o))) corners(static_cast<QWidget*>(o));
    }
    return QObject::eventFilter(o, e);
}

bool inCompactWindow(const QWidget* w) {
    for (const QWidget* top = w ? w->window() : nullptr; top; top = top->parentWidget() ? top->parentWidget()->window() : nullptr) {
        if (top->property("plainControls").toBool()) return true;
        if (top->windowType() != Qt::Popup && top->windowType() != Qt::ToolTip) return false;
    }
    return false;
}

double cornerFor(const QWidget* w, double usual, double compact) { return inCompactWindow(w) ? compact : usual; }

void applyNativeTitleBar(QWidget* window) {
#ifdef Q_OS_WIN
    if (!window) return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    const Palette& t = Theme::p();
    const BOOL dark = t.dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20 , &dark, sizeof(dark));
    const COLORREF c = RGB(t.bg.red(), t.bg.green(), t.bg.blue());
    DwmSetWindowAttribute(hwnd, 35 , &c, sizeof(c));
    DwmSetWindowAttribute(hwnd, 34 , &c, sizeof(c));
    const COLORREF text = RGB(t.text.red(), t.text.green(), t.text.blue());
    DwmSetWindowAttribute(hwnd, 36 , &text, sizeof(text));
#else
    Q_UNUSED(window);
#endif
}
