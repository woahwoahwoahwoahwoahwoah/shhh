#pragma once
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <QKeySequence>
#include <QWidget>
#include <functional>

class QLabel;
class QSizeGrip;
class QHBoxLayout;
class QVBoxLayout;
class IconView;
class ElidedLabel;
class Menu;
class Tween;

namespace CaptureExclusion {
bool supported();
bool apply(QWidget* window, bool exclude, QString* why = nullptr);
bool isExcluded(QWidget* window);
void setOpaque(QWidget* window, bool opaque);
bool isOpaque(const QWidget* window);
QString unsupportedReason();
}

struct FloaterKind {
    QString id;
    QString title;
    QString icon;
    QString description;
    QSize size;
    bool takesFocus = false;
    std::function<void(class FloaterWindow*, QVBoxLayout* body)> build;
    bool resizable = true;
    std::function<void(class FloaterWindow*, Menu& menu)> options;
    bool classic = false;
};

class FloaterWindow : public QWidget {
    Q_OBJECT
public:
    FloaterWindow(const FloaterKind& kind, const QString& instanceId, int number);
    QString kindId() const { return m_kind.id; }
    QString instanceId() const { return m_id; }
    QString title() const;
    bool onTop() const { return m_onTop; }
    void setOnTop(bool on);
    double opacityLevel() const { return m_opacity; }
    void setOpacityLevel(double v);
    bool hideFromCapture() const { return m_hideCapture; }
    bool capturedHidden() const { return m_captureApplied; }
    QString captureNote() const { return m_captureNote; }
    void setHideFromCapture(bool on, bool quiet = false);
    void present();
    void setTakesKeyboard(bool on);
    bool takesKeyboard() const { return m_kind.takesFocus || m_takesKeyboard; }
    std::function<bool()> canClose;
    void saveState() const;
    QVBoxLayout* body() const { return m_body; }
    void addTitleWidget(QWidget* w);
    void setTitleDetail(const QString& text);
    bool locked() const { return m_locked; }
    void setLocked(bool on);
    bool clickThrough() const { return m_clickThrough; }
    void setClickThrough(bool on);
    static QString settingKey(const QString& instanceId, const char* name);
    void setPreferredSize(const QSize& size) { m_preferred = size; }

signals:
    void closed(const QString& instanceId);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void moveEvent(QMoveEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;
    void closeEvent(QCloseEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;

private:
    void applyFlags();
    void applyCapture();
    void startOpening();
    void rise(double t);
    void settle();
    QRect restingPlace() const;
    void showMenu(const QPoint& globalPos);
    QRect freePlace(const QSize& size) const;

    FloaterKind m_kind;
    QString m_id;
    int m_number = 1;
    bool m_onTop = true;
    bool m_takesKeyboard = false;
    bool m_locked = false;
    bool m_clickThrough = false;
    bool m_hideCapture = false;
    bool m_captureApplied = false;
    QString m_captureNote;
    double m_opacity = 1.0;
    QWidget* m_grip = nullptr;
    QHBoxLayout* m_titleRow = nullptr;
    QLabel* m_titleLabel = nullptr;
    ElidedLabel* m_detail = nullptr;
    IconView* m_captureMark = nullptr;
    QVBoxLayout* m_body = nullptr;
    QSizeGrip* m_sizeGrip = nullptr;
    QPoint m_dragOffset;
    bool m_dragging = false;
    QSize m_preferred;
    QTimer m_save;
    Tween* m_opening = nullptr;
    QPoint m_rest;
    int m_drop = 0;
    bool m_rising = false;
    bool m_waiting = false;
};

namespace FloaterPopups {
void install();
QWidget* floaterOf(const QWidget* dialog);
void place(QWidget* dialog);
}

class FloaterManager : public QObject {
    Q_OBJECT
public:
    static FloaterManager& instance();
    const QVector<FloaterKind>& kinds() const { return m_kinds; }
    const FloaterKind* kind(const QString& id) const;
    void registerKind(const FloaterKind& kind);
    FloaterWindow* open(const QString& kindId);
    QVector<FloaterWindow*> openFloaters() const;
    FloaterWindow* find(const QString& instanceId) const;
    void closeAll();
    void restore();
    void hideAll();
    void showAll();
    void toggleAll();
    void setUnder(QWidget* window);
    void restack();
    bool anyShown() const;
    int hiddenCount() const;
    QKeySequence hotkey() const;
    bool setHotkey(const QKeySequence& keys, QString* error = nullptr);
    bool hotkeyActive() const { return m_hotkeyOn; }
    bool hideNewFromCapture() const;
    void setHideNewFromCapture(bool on);
    void setHideAllFromCapture(bool on);

signals:
    void changed();

private:
    FloaterManager();
    void remember();
    bool registerHotkey(const QKeySequence& keys, QString* error);
    bool m_hotkeyOn = false;
    QObject* m_filter = nullptr;
    QVector<FloaterKind> m_kinds;
    QVector<QPointer<FloaterWindow>> m_open;
    QPointer<QWidget> m_under;
    bool m_restoring = false;
};
