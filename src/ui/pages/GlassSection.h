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

class GlassSection : public QWidget {
    Q_OBJECT
public:
    enum class Place { Settings, Editor };
    explicit GlassSection(Place place = Place::Settings, QWidget* parent = nullptr);
    std::function<QString()> askPicture;
    void choosePicture();
protected:
    void showEvent(QShowEvent* e) override;
private:
    void sync();
    QString named(const char* name) const;
    Place m_place;
    Toggle* m_enabled = nullptr;
    QList<Chip*> m_looks;
    QLabel* m_lookNote = nullptr;
    QList<QWidget*> m_pictureRows;
    QList<QWidget*> m_glassRows;
    QLabel* m_pictureInfo = nullptr;
    QAbstractButton* m_remove = nullptr;
    SegmentedControl* m_fit = nullptr;
    Dropdown* m_position = nullptr;
    Slider* m_scale = nullptr;
    Toggle* m_animate = nullptr;
    QWidget* m_animateRow = nullptr;
    QWidget* m_preview = nullptr;
    QList<std::function<void()>> m_syncers;
};

class GlassPreview : public QWidget {
public:
    explicit GlassPreview(QWidget* parent = nullptr);
    QSize sizeHint() const override { return {420, 190}; }
protected:
    void paintEvent(QPaintEvent*) override;
};
