#pragma once
#include "PianoLook.h"

#include <QColor>
#include <QList>
#include <QPointer>
#include <QVector>
#include <QWidget>
#include <functional>
#include <optional>

class Button;
class QGraphicsOpacityEffect;
class QLabel;
class QScrollArea;
class QVBoxLayout;
class TabBar;
class Tween;

class LookPanel : public QWidget {
    Q_OBJECT
public:
    explicit LookPanel(QWidget* anchor, QWidget* edge = nullptr, const QList<QWidget*>& keepOpen = {});
    void popup();
    void dismiss();
    bool closing() const { return m_closing; }
    TabBar* tabs() const { return m_tabs; }
signals:
    void closed();
protected:
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject* o, QEvent* e) override;
private:
    using Get = std::function<int(const PianoLook&)>;
    using Set = std::function<void(PianoLook&, int)>;
    using Shown = std::function<bool(const PianoLook&)>;
    void place();
    void sync();
    void change(const std::function<void(PianoLook&)>& fn);
    void addRow(const QString& title, QWidget* control, const QString& tip = {}, const Shown& shown = {}, bool sub = false);
    void startGroup();
    QWidget* toggle(const char* name, bool PianoLook::* m);
    QWidget* slider(const char* name, int PianoLook::* m, int min, int max, const QString& suffix);
    QWidget* seconds(const char* name, int PianoLook::* m, int minMs, int maxMs);
    QWidget* list(const char* name, int PianoLook::* m, const QStringList& options, const QStringList& descriptions = {});
    QWidget* color(const char* name, QColor PianoLook::* m, const std::function<QColor(const PianoLook&)>& usual, const QString& back);
    void buildNotes();
    void buildLetters();
    void buildLights();
    void buildKeys();

    QPointer<QWidget> m_anchor, m_edge;
    QList<QPointer<QWidget>> m_keepOpen;
    QScrollArea* m_scroll = nullptr;
    QWidget* m_content = nullptr;
    QWidget* m_pages[4] = {};
    QVBoxLayout* m_page = nullptr;
    QWidget* m_group = nullptr;
    TabBar* m_tabs = nullptr;
    Button* m_reset = nullptr;
    QVector<std::function<void(const PianoLook&)>> m_syncs;
    std::optional<PianoLook> m_before;
    QGraphicsOpacityEffect* m_fade = nullptr;
    Tween* m_tween = nullptr;
    double m_shown = 0;
    bool m_closing = false;
    static constexpr int kShadow = 14;
    static constexpr int kWidth = 396;
};
