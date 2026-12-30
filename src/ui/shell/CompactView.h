#pragma once
#include <QList>
#include <QStringList>
#include <QWidget>

class Button;
class Dropdown;
class BriefRow;
class IconButton;
class NumberField;
class QLabel;
class QVBoxLayout;
class QStackedWidget;
class Panel;
class SegmentedControl;
class SliderField;
class TabBar;
class Toggle;

class FocusKeeper;

class CompactPage : public QWidget {
    Q_OBJECT
public:
    CompactPage(const QString& key, const QString& title, QWidget* parent = nullptr) : QWidget(parent), m_key(key), m_title(title) {}
    QString key() const { return m_key; }
    QString title() const { return m_title; }
    virtual void refresh() = 0;
    QVBoxLayout* scrolled(const QString& name);
protected:
    void showEvent(QShowEvent* e) override {
        QWidget::showEvent(e);
        refresh();
    }
private:
    QString m_key, m_title;
};

class CompactView : public CompactPage {
    Q_OBJECT
public:
    explicit CompactView(QWidget* parent = nullptr);
    void refresh() override;
private:
    void refreshSheets();
    void refreshMore();
    QWidget* buildPlayer();
    QWidget* buildPlayback();
    QWidget* buildHumanize();
    QWidget* buildMidi();
    void refreshHumanize();
    ::Panel* section(const QString& key, const QString& title, const QString& description, QWidget* content);
    QLabel* m_title;
    QLabel* m_detail;
    Dropdown* m_sheets;
    QStringList m_sheetIds;
    IconButton* m_back;
    Button* m_play;
    IconButton* m_next;
    IconButton* m_stop;
    SegmentedControl* m_mode;
    SliderField* m_speed;
    Toggle* m_sustain;
    QWidget* m_sustainMore;
    SegmentedControl* m_sustainMode;
    QLabel* m_sustainText;
    Toggle* m_noDoubles;
    Toggle* m_fullKeyboard;
    NumberField* m_transpose;
    NumberField* m_octave;
    Toggle* m_smartTranspose;
    QList<::Panel*> m_sections;
    ::Panel* m_tracks;
    BriefRow* m_humanizeRow;
    BriefRow* m_humanizeEvery;
    QLabel* m_humanizeNow;
    QLabel* m_tracksNow;
    QLabel* m_velocityNow;
    QLabel* m_midiNow;
};

class CompactWindow : public QWidget {
    Q_OBJECT
public:
    explicit CompactWindow(QWidget* owner);
    static constexpr int kShadow = 10;
    static constexpr int kTitle = 34;
    static constexpr int kTabs = 38;
    static constexpr int kWidth = 372;
    static constexpr int kContent = 550;
    static constexpr int kLeastContent = 400;
    static constexpr int kMostContent = 860;
    static constexpr int kAround = kTitle + kTabs + 2 * kShadow - 2;
    int contentHeight() const { return height() - kAround; }
    void setContentHeight(int px, bool keep = true);
    QWidget* grip() const { return m_grip; }
    CompactView* view() const { return m_view; }
    QWidget* titleBar() const { return m_bar; }
    TabBar* tabs() const { return m_tabs; }
    void addPage(CompactPage* page);
    void showLastPage();
    bool showPage(const QString& key);
    CompactPage* page() const;
    FocusKeeper* keeper() const { return m_keeper; }
    bool pinned() const { return m_pinned; }
    void setPinned(bool on);
    void present(const QRect& from = {}, bool animate = false);
    void dismiss(bool animate = false);
signals:
    void expandRequested();
    void closeRequested();
    void pageChanged(const QString& key);
protected:
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void moveEvent(QMoveEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void changeEvent(QEvent* e) override;
    void hideEvent(QHideEvent* e) override;
    void closeEvent(QCloseEvent* e) override;
private:
    QRect placeBeside(const QRect& from) const;
    void applyOnTop();
    void fitTo(const QRect& area);
    void rebuildTabs();
    QWidget* m_bar;
    QWidget* m_tabSlot;
    TabBar* m_tabs = nullptr;
    QStackedWidget* m_pages;
    CompactView* m_view;
    FocusKeeper* m_keeper;
    IconButton* m_pin;
    QPoint m_dragOffset;
    QWidget* m_grip;
    int m_content = kContent;
    bool m_pinned = true;
    bool m_dragging = false;
    bool m_placing = false;
};
