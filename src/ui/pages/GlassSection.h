#pragma once
#include "ui/Glass.h"

#include <QWidget>
#include <functional>

class Chip;
class Dropdown;
class QLabel;
class QAbstractButton;
class SegmentedControl;
class Toggle;

class GlassSection : public QWidget {
    Q_OBJECT
public:
    explicit GlassSection(QWidget* parent = nullptr);
    void setValue(const GlassSettings& now, const GlassSettings& saved, Glass* look);
    const GlassSettings& value() const { return m_now; }
    std::function<void(const GlassSettings&, bool moving)> edited;
    std::function<void()> settled;
    std::function<void()> backToSaved;
    std::function<QString()> askPicture;
    void choosePicture();
private:
    void change(const GlassSettings& s, bool moving = false);
    void sync();
    static QString named(const char* name);
    GlassSettings m_now, m_saved;
    Glass* m_look = nullptr;
    Toggle* m_enabled = nullptr;
    QList<Chip*> m_looks;
    QLabel* m_lookNote = nullptr;
    QList<QWidget*> m_pictureRows;
    QList<QWidget*> m_glassRows;
    QLabel* m_pictureInfo = nullptr;
    QAbstractButton* m_remove = nullptr;
    QAbstractButton* m_back = nullptr;
    SegmentedControl* m_fit = nullptr;
    Dropdown* m_position = nullptr;
    Toggle* m_animate = nullptr;
    QWidget* m_animateRow = nullptr;
    QList<std::function<void()>> m_syncers;
};
