#pragma once
#include <QWidget>
#include <functional>

class Chip;
class Dropdown;
class QLabel;
class QAbstractButton;
class SegmentedControl;
class Slider;
class Toggle;

// Glass and background: Glass on or off (off by default), a look to start from, how the glass is
// made (transparency, frost, blur), its edges and light, and the picture behind it. Every change
// shows at once. It stands in two places, the same settings in both, always in step:
//   Settings › Themes & Appearance, with a small preview of its own;
//   the Theme Editor's Glass section, where the editor's preview shows it on the theme being edited.
class GlassSection : public QWidget {
    Q_OBJECT
public:
    enum class Place { Settings, Editor };
    explicit GlassSection(Place place = Place::Settings, QWidget* parent = nullptr);
    // Choosing a picture (a file dialog; tests answer it).
    std::function<QString()> askPicture;
    void choosePicture();
protected:
    void showEvent(QShowEvent* e) override;
private:
    void sync();
    QString named(const char* name) const;    // an object name: the editor's begin with "editor-"
    Place m_place;
    Toggle* m_enabled = nullptr;
    QList<Chip*> m_looks;
    QLabel* m_lookNote = nullptr;
    QList<QWidget*> m_pictureRows;            // settings of the picture: shown while there is one
    QList<QWidget*> m_glassRows;              // settings of the glass: dimmed while it's off
    QLabel* m_pictureInfo = nullptr;
    QAbstractButton* m_remove = nullptr;
    SegmentedControl* m_fit = nullptr;
    Dropdown* m_position = nullptr;
    Slider* m_scale = nullptr;
    Toggle* m_animate = nullptr;
    QWidget* m_animateRow = nullptr;
    QWidget* m_preview = nullptr;
    QList<std::function<void()>> m_syncers;   // each slider back in step with the settings
};

// The look of glass in small: the backdrop, a sidebar, the workspace and two cards.
class GlassPreview : public QWidget {
public:
    explicit GlassPreview(QWidget* parent = nullptr);
    QSize sizeHint() const override { return {420, 190}; }
protected:
    void paintEvent(QPaintEvent*) override;
};
