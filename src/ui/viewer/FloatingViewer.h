#pragma once
#include <QPointer>
#include <QSet>
#include <QVector>
#include <functional>
#include <QTimer>
#include <QWidget>

class QSizeGrip;
class QVBoxLayout;
class QLabel;

struct FloatingSettings {
    enum Layout { Bar, Mini, Expanded };
    Layout layout = Mini;
    double opacity = 1.0;
    bool showPrevious = true, showUpcoming = true, showControls = true;
    bool showTimeline = true;
    bool onTop = true, locked = false, clickThrough = false;
    bool hideFromCapture = false;
    int density = 1;
    QString corner = QStringLiteral("top-right");
    QRect geometry;
    bool keyboard = false;
    static FloatingSettings load(const QString& viewer = QStringLiteral("main"));
    void save(const QString& viewer = QStringLiteral("main")) const;
    static QStringList layoutNames();
};

class PianoKeyboard;
class FloatingViewer : public QWidget {
    Q_OBJECT
public:
    explicit FloatingViewer(const QString& instanceId = QStringLiteral("main"), int number = 1, QWidget* parent = nullptr);
    QString instanceId() const { return m_id; }
    int number() const { return m_number; }
    QString title() const;
    void setKeyboard(bool on);
    bool keyboardShown() const { return m_settings.keyboard; }
    void applySettings();
    FloatingSettings settings() const { return m_settings; }
    void setLayoutMode(FloatingSettings::Layout l);
    void showViewer();
    QRect snapped(const QRect& r) const;

signals:
    void expandRequested();
    void closed();
    void anotherRequested();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void moveEvent(QMoveEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void closeEvent(QCloseEvent* e) override;
    void showEvent(QShowEvent* e) override;

private:
    void applyCapture();
    QString m_captureWhy;
    void rebuildBody();
    void refresh();
    void placeInitially();
    void showMenu(const QPoint& globalPos);
    bool inGrip(const QPoint& p) const;

    QString m_id;
    int m_number = 1;
    FloatingSettings m_settings;
    QVBoxLayout* m_body = nullptr;
    QWidget* m_grip = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_status = nullptr;
    QSizeGrip* m_sizeGrip = nullptr;
    QWidget* m_strip = nullptr;
    QWidget* m_controls = nullptr;
    QPoint m_dragOffset;
    bool m_dragging = false;
    int m_shownState = -1;
    QTimer m_saveGeometry;
};

class FloatingViewers : public QObject {
    Q_OBJECT
public:
    static FloatingViewers& instance();
    FloatingViewer* show();
    FloatingViewer* openNew();
    FloatingViewer* first() const;
    QVector<FloatingViewer*> viewers() const;
    int count() const { return int(viewers().size()); }
    void close(FloatingViewer* v);
    void closeAll();
    void shutdown();
    void restore();
    void applySettings();
    void hide(FloatingViewer* v);
    void hideAll();
    void showAll();
    bool anyShown() const;
    int hiddenCount() const;
    std::function<void()> onExpand;
signals:
    void changed();
private:
    FloatingViewers() = default;
    FloatingViewer* make(const QString& id);
    void remember() const;
    QVector<QPointer<FloatingViewer>> m_viewers;
    QSet<QString> m_hidden;
    bool m_shuttingDown = false;
};
