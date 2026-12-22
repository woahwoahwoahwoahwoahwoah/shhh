#pragma once
#include <QStringList>
#include <QVector>
#include <QWidget>

class FloaterWindow;
class Menu;
class QLabel;
class QVBoxLayout;

struct FloatingSettings {
    enum Layout { Bar, Mini, Expanded };
    Layout layout = Mini;
    bool showPrevious = true, showUpcoming = true, showControls = true;
    bool showTimeline = true;
    bool locked = false, clickThrough = false;
    int density = 1;
    static FloatingSettings load();
    void save() const;
    static QStringList layoutNames();
};

class VisualViewerPane : public QWidget {
    Q_OBJECT
public:
    explicit VisualViewerPane(FloaterWindow* window);
    FloatingSettings::Layout layoutMode() const { return m_layout; }
    static QSize sizeFor(FloatingSettings::Layout l);
    void setLayoutMode(FloatingSettings::Layout l);
    bool keyboardShown() const { return m_keyboard; }
    void setKeyboard(bool on);
    void applySettings();
    void addOptions(Menu& m);

private:
    void rebuild();
    void refresh();
    FloaterWindow* m_window;
    FloatingSettings m_settings;
    FloatingSettings::Layout m_layout = FloatingSettings::Mini;
    bool m_keyboard = false;
    QVBoxLayout* m_body = nullptr;
    QWidget* m_strip = nullptr;
    QWidget* m_controls = nullptr;
    QLabel* m_status = nullptr;
    int m_shownState = -1;
};

void buildVisualViewerFloater(FloaterWindow* w, QVBoxLayout* body);

namespace VisualViewers {
inline const QString kKind = QStringLiteral("visual-viewer");
QVector<FloaterWindow*> all();
FloaterWindow* first();
FloaterWindow* show();
FloaterWindow* openNew();
void closeAll();
VisualViewerPane* pane(FloaterWindow* w);
QWidget* noteStrip(bool big, bool plain = false);
void migrate();
}
