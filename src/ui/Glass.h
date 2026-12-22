#pragma once
#include <QColor>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QPixmap>
#include <QPointer>
#include <QString>
#include <QVector>
#include <QWidget>
#include <memory>

class QMovie;
class QPainter;
struct Palette;

struct GlassSettings {
    enum class Fit { Fill, Fit, Center };
    bool enabled = false;
    int overall = 70;
    int intensity = 40;
    int transparency = 60;
    int blur = 45;
    int borders = 50;
    int highlights = 50;
    int dim = 40;
    QString picture;
    Fit fit = Fit::Fill;
    int scale = 100;
    int focusX = 50, focusY = 50;
    bool animate = true;
    static GlassSettings forTheme(const QString& themeId);
    void saveFor(const QString& themeId) const;
    static GlassSettings defaults() { return {}; }
    bool operator==(const GlassSettings& o) const = default;
    struct Look { const char* name; const char* description; int overall, intensity, transparency, blur, borders, highlights, dim; };
    static const QVector<Look>& looks();
    void use(const Look& look);
    int lookIndex() const;
};

class Glass : public QObject {
    Q_OBJECT
public:
    enum class Layer { Chrome, Workspace, Card, Dialog, Floating, Control };
    static Glass& instance();
    static std::unique_ptr<Glass> sample();
    ~Glass() override;
    const GlassSettings& settings() const { return m_s; }
    bool active() const { return m_s.enabled; }
    void show(const GlassSettings& s, bool moving = false);
    void setSettings(const GlassSettings& s);
    void followTheme(const QString& themeId);
    void saveFor(const QString& themeId, const GlassSettings& s);
    void forget(const QString& themeId);
    void copyTo(const QString& fromThemeId, const QString& toThemeId);
    bool onFor(const QString& themeId) const;
    void commit();
    void styled() { m_restylePending = false; }
    void reset();
    void prune(const QStringList& keep = {});

    static QString importPicture(const QString& path, QString* error = nullptr);
    bool setPicture(const QString& path, QString* error = nullptr);
    void clearPicture();
    bool hasPicture() const;
    QString pictureInfo() const;
    QString pictureNote() const;
    bool animatedPicture() const;
    bool moving() const;
    static QString fileFilter();
    static QImage readPicture(const QString& path, QString* error = nullptr);
    static constexpr qint64 kMaxSharedPicture = 24ll * 1024 * 1024;
    static QJsonObject toJson(const GlassSettings& s, QString* note = nullptr);
    static GlassSettings fromJson(const QJsonObject& o, QString* note = nullptr);
    static QRectF placement(const QSize& image, const QSizeF& out, const GlassSettings& s, double dpr);

    bool covers(const QWidget* w) const;
    QColor surface(const QColor& c, Layer layer, const QWidget* w) const;
    QColor tint(const QColor& c, Layer layer) const;
    QColor tint(const QColor& c, Layer layer, const Palette& t) const;
    double alpha(Layer layer) const;
    void paint(QPainter& p, const QWidget* w, const QRectF& r, double radius, const QColor& base, const QColor& line, Layer layer);
    QColor pane(const QColor& c, double hover, const QColor& ink = QColor()) const;
    void paintPane(QPainter& p, const QRectF& r, double radius, const QColor& fill, const QColor& line, double hover) const;
    void paintWindow(QPainter& p, const QWidget* window, const QRect& target, const QColor& base, Layer layer);
    void paintSample(QPainter& p, const QRectF& target, double radius, const QRectF& whole, const Palette& t, const QColor& base, Layer layer);
    Palette adjust(const Palette& p) const;
    double veil() const;
    double veil(const Palette& t) const;

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

signals:
    void changed(bool restyle);
    void frameChanged();

private:
    explicit Glass(bool app);
    static QString folder();
    void load() const;
    void loadPicture();
    void stopMovie();
    void updateMotion();
    void measurePicture();
    QImage source() const;
    QImage scaledPicture(int side);
    const QImage& shownAt(const QSizeF& size);
    QVector<QImage> m_halves;
    qint64 m_halvesOf = 0;
    const QImage& soft();
    const QImage& ambient();
    QPixmap composed(const QSize& px, double dpr, const Palette& t);
    QColor over(const QColor& base, Layer layer, const Palette& t) const;
    void sheen(QPainter& p, const QRectF& r, double radius, const Palette& t) const;
    QWidget* home() const;

    bool m_app = true;
    bool m_watching = false;
    GlassSettings m_s;
    mutable bool m_loaded = false;
    bool m_restylePending = false;
    QImage m_still;
    bool m_seeThrough = false;
    QString m_format;
    int m_frames = 0;
    QString m_note;
    std::unique_ptr<QMovie> m_movie;
    QImage m_frame;
    int m_frameNo = 0;
    QElapsedTimer m_lastFrame;
    QColor m_bright;
    QColor m_dark;
    mutable quint64 m_veilKey = 0;
    mutable double m_veil = 0;
    QHash<int, QImage> m_scaled;
    QImage m_soft, m_ambient;
    quint64 m_softKey = 0, m_ambientKey = 0;
    struct Cached { QSize size; quint64 key = 0; QPixmap pixmap; };
    QVector<Cached> m_cache;
    quint64 m_pictureNo = 1;
    quint64 m_generation = 1;
    mutable QPointer<QWidget> m_home;
};

class GlassRoot : public QWidget {
public:
    using QWidget::QWidget;
protected:
    void paintEvent(QPaintEvent* e) override;
};
