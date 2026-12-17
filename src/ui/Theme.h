#pragma once
#include <QColor>
#include <QFont>
#include <QObject>
#include <QString>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVector>
#include <optional>

// One complete set of design tokens. Add a theme by appending a Palette in Theme.cpp.
struct Palette {
    QString id;
    QString name;
    QString blurb;
    bool dark = true;
    QColor bg;            // window chrome: top bar + sidebar
    QColor sheet;         // main workspace surface
    QColor panel;         // cards
    QColor raised;        // inputs, active nav, chips
    QColor hover;         // hover fills
    QColor border;        // hairlines
    QColor borderStrong;  // control outlines
    QColor borderHover;
    QColor text, text2, text3;
    QColor accent;        // primary actions, focus, active icon, logo
    QColor onAccent;
    QColor success, warning, danger, info;
    QColor menu;          // popup menus and toasts
    QColor selection;     // selected text and selected rows
    QColor pianoKeys;     // the light on a sounding piano key (both pianos); invalid in a theme: its accent
    double edgeLight = -1;    // top-edge highlight strength on cards (0–0.12); < 0: the default for dark/light
    double radius = 1.0;      // corner roundness, as a share of shhh's own radii (0.4–1.6)
    QString source;       // "builtin", "custom" or "extension:<id>"
    bool builtin() const { return source == QLatin1String("builtin"); }
    bool custom() const { return source == QLatin1String("custom"); }
};

// A color a theme lets the user choose, for the theme editor.
struct ThemeToken {
    const char* key;
    const char* label;
    const char* group;
    QColor Palette::* member;
    const char* description = "";   // what it colors, for the editor
    bool advanced = false;          // shown under Advanced colors
};

// A theme as a file, to share: a .shhhtheme (JSON) — see the README's "Theme files".
//   {"format": "shhh-theme", "version": 1, "name": …, "dark": …, "colors": {token: "#RRGGBB"},
//    "interface": {"radius": 1.0, "edgeLight": 0.045}, "noteColors": {role key: "#RRGGBB"}}
struct ThemeFile {
    Palette palette;                 // id empty, source "custom"
    QHash<int, QColor> noteColors;   // SyntaxRole → color (only the theme's own)
};

class Theme : public QObject {
    Q_OBJECT
public:
    static Theme& instance();
    // The palette everything paints with: the theme in use — as Glass shows it, while Glass is on.
    static const Palette& p() { return instance().m_effective; }
    // The theme in use itself, never touched by Glass (what's saved, edited, compared).
    const Palette& base() const { return m_current; }

    // Built-in themes, then the user's own, then any from enabled extensions.
    const QVector<Palette>& themes() const { return m_themes; }
    const Palette* find(const QString& id) const;
    QString currentId() const { return m_current.id; }
    void setTheme(const QString& id);
    void apply();

    // Custom themes (themes.json). save() creates or updates and returns the id;
    // saving the theme in use applies it at once.
    static const QVector<ThemeToken>& tokens();
    static Palette finish(Palette p);        // fills derived colors (hover border, text on accent, …)
    QString saveCustom(Palette p, QString* error = nullptr);
    QString duplicate(const QString& id, const QString& name = {});
    bool rename(const QString& id, const QString& name, QString* error = nullptr);   // your own themes only
    bool removeCustom(const QString& id);
    QString uniqueName(const QString& base) const;
    void reloadCustom();

    // WCAG contrast ratio (1–21) and the checks the theme creator shows.
    static double contrast(const QColor& a, const QColor& b);
    struct ContrastIssue { QString what; double ratio; double needed; };
    static QVector<ContrastIssue> contrastIssues(const Palette& p);
    static Palette fixContrast(Palette p);   // nudges text colors until the checks pass

    // Theme files.
    static constexpr const char* kFileFormat = "shhh-theme";
    static constexpr int kFileVersion = 1;
    static QByteArray toFile(const Palette& p, const QHash<int, QColor>& noteColors);
    // Checks everything before anything is used; nullopt with the reason in `error` when the
    // file isn't a theme shhh can read (not JSON, another format, a newer version, bad colors).
    static std::optional<ThemeFile> fromFile(const QByteArray& data, QString* error);

    // Live preview: the whole app shows `p` until endPreview() (nothing is saved meanwhile).
    // `moving`: one step of a drag in the editor. What's on screen is shown in the new colors at
    // once; pages not on screen, and the corners of text fields, follow with the preview that settles it.
    void preview(const Palette& p, bool moving = false);
    void endPreview();
    bool previewing() const { return m_previewing; }
    bool settled() const { return m_settled; }   // everything there is has the palette's colors, or gets them before it's seen

    static bool motion() { return instance().m_motion; }
    void setMotion(bool on);
    static int ms(int duration) { return instance().m_motion ? duration : 0; }

signals:
    void aboutToChange();   // the theme is about to switch (the window takes a picture to fade from)
    void changed();

private:
    Theme();
    void rebuildList();
    bool saveCustomFile() const;
    void setCurrent(const Palette& p) { m_current = p; syncEffective(); }
    void syncEffective();
    void glassChanged(bool restyle);
    // The app's stylesheet never changes: its colors are roles of the app's palette. A widget keeps the
    // ones it was styled with until it's styled again, one by one: what's on screen at once, the rest
    // in idle moments — or as it's shown, if that comes first.
    void restyle(bool moving);
    void dress(QWidget* w, bool moving = false);
    bool corners(QWidget* w);   // the theme's roundness on a widget the stylesheet rounds; true: it was changed
    bool eventFilter(QObject* o, QEvent* e) override;
    QSet<const QObject*> m_stale;           // not on screen, in the colors of before
    QVector<QPointer<QWidget>> m_queue;     // …in the order they're done
    QTimer m_idle;
    QVector<Palette> m_builtin, m_custom;
    QVector<Palette> m_themes;
    Palette m_current;
    Palette m_effective;        // m_current, or as Glass shows it
    QString m_savedId;          // the theme in use, while a preview shows something else
    bool m_previewing = false;
    bool m_settled = true;
    bool m_motion = true;
};

QColor mix(const QColor& a, const QColor& b, double t);
QColor withAlpha(QColor c, double a);
// Dark/light native caption matching the current theme (Windows 10 20H1+ / 11; no-op elsewhere).
class QWidget;
void applyNativeTitleBar(QWidget* window);

QFont uiFont(int px, QFont::Weight weight = QFont::Normal, bool display = false, double spacing = 0.0);
