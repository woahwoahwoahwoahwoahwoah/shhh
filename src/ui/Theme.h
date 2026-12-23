#pragma once
#include <QColor>
#include <QFont>
#include <QObject>
#include <QString>
#include <QHash>
#include <QJsonObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVector>
#include <optional>

struct Palette {
    QString id;
    QString name;
    QString blurb;
    bool dark = true;
    QColor bg;
    QColor sheet;
    QColor panel;
    QColor raised;
    QColor hover;
    QColor border;
    QColor borderStrong;
    QColor borderHover;
    QColor text, text2, text3;
    QColor accent;
    QColor onAccent;
    QColor success, warning, danger, info;
    QColor menu;
    QColor selection;
    QColor pianoKeys;
    double edgeLight = -1;
    double radius = 1.0;
    QString source;
    bool builtin() const { return source == QLatin1String("builtin"); }
    bool custom() const { return source == QLatin1String("custom"); }
};

struct ThemeToken {
    const char* key;
    const char* label;
    const char* group;
    QColor Palette::* member;
    const char* description = "";
    bool advanced = false;
};

struct ThemeFile {
    Palette palette;
    QHash<int, QColor> noteColors;
    QJsonObject glass;
};

class Theme : public QObject {
    Q_OBJECT
public:
    static Theme& instance();
    static const Palette& p() { return instance().m_effective; }
    const Palette& base() const { return m_current; }

    const QVector<Palette>& themes() const { return m_themes; }
    const Palette* find(const QString& id) const;
    QString currentId() const { return m_current.id; }
    void setTheme(const QString& id);
    void apply();

    static const QVector<ThemeToken>& tokens();
    static Palette finish(Palette p);
    QString saveCustom(Palette p, QString* error = nullptr);
    QString duplicate(const QString& id, const QString& name = {});
    bool rename(const QString& id, const QString& name, QString* error = nullptr);
    bool removeCustom(const QString& id);
    QString uniqueName(const QString& base) const;
    void reloadCustom();

    static double contrast(const QColor& a, const QColor& b);
    struct ContrastIssue { QString what; double ratio; double needed; };
    static QVector<ContrastIssue> contrastIssues(const Palette& p);
    static Palette fixContrast(Palette p);

    static constexpr const char* kFileFormat = "shhh-theme";
    static constexpr int kFileVersion = 1;
    static QByteArray toFile(const Palette& p, const QHash<int, QColor>& noteColors, const QJsonObject& glass = {});
    static constexpr int kMaxFileBytes = 40 << 20;
    static std::optional<ThemeFile> fromFile(const QByteArray& data, QString* error);

    void preview(const Palette& p, bool moving = false);
    void endPreview();
    bool previewing() const { return m_previewing; }
    bool settled() const { return m_settled; }

    static bool motion() { return instance().m_motion; }
    void setMotion(bool on);
    static int ms(int duration) { return instance().m_motion ? duration : 0; }

signals:
    void aboutToChange();
    void changed();

private:
    Theme();
    void rebuildList();
    bool saveCustomFile() const;
    void setCurrent(const Palette& p) { m_current = p; syncEffective(); }
    void syncEffective();
    void glassChanged(bool restyle);
    void restyle(bool moving);
    void dress(QWidget* w, bool moving = false);
    bool corners(QWidget* w);
    bool eventFilter(QObject* o, QEvent* e) override;
    QSet<const QObject*> m_stale;
    QVector<QPointer<QWidget>> m_queue;
    QTimer m_idle;
    QVector<Palette> m_builtin, m_custom;
    QVector<Palette> m_themes;
    Palette m_current;
    Palette m_effective;
    QString m_savedId;
    bool m_previewing = false;
    bool m_settled = true;
    bool m_motion = true;
};

QColor mix(const QColor& a, const QColor& b, double t);
QColor withAlpha(QColor c, double a);
QColor fieldColor(const Palette& p);
class QWidget;
void applyNativeTitleBar(QWidget* window);

QFont uiFont(int px, QFont::Weight weight = QFont::Normal, bool display = false, double spacing = 0.0);
