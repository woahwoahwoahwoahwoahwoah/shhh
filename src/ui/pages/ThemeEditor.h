#pragma once
#include "ui/Glass.h"
#include "ui/Theme.h"

#include <QHash>
#include <QTimer>
#include <QWidget>
#include <functional>
#include <memory>

class Button;
class IconButton;
class QLabel;
class QLineEdit;
class QStackedWidget;
class QVBoxLayout;
class GlassSection;
class SegmentedControl;
class Tag;
class Toggle;
class ValueControl;
namespace ThemeEditorParts { class ColorRow; class Preview; }

class ThemeEditor : public QWidget {
    Q_OBJECT
public:
    explicit ThemeEditor(QWidget* parent = nullptr);
    ~ThemeEditor() override;

    void open(const QString& id);
    QString editingId() const { return m_editingId; }
    bool isNew() const { return m_editingId.isEmpty(); }
    QString basedOnName() const { return m_basedOn; }
    bool dirty() const;
    const Palette& draft() const { return m_draft; }
    const QHash<int, QColor>& draftNotes() const { return m_draftNotes; }
    const GlassSettings& draftGlass() const { return m_draftGlass; }
    const GlassSettings& savedGlass() const { return m_savedGlass; }
    bool modified(const QString& property) const;

    void setName(const QString& name);
    void setColor(const QString& token, const QColor& c);
    void setNoteColor(int role, const QColor& c);
    void setDark(bool dark);
    void setRadius(double radius);
    void setEdgeLight(double strength);
    void setGlass(const GlassSettings& glass, bool moving = false);
    void revert(const QString& property);
    void discardChanges();
    void fixContrast();

    bool save(bool use, QString* error = nullptr);
    bool saveAs(const QString& name, QString* error = nullptr);
    std::function<bool(int issues)> confirmLowContrast;
    std::function<std::optional<QString>(const QString& suggestion)> askSaveAsName;

    void setLivePreview(bool on);
    bool livePreview() const { return m_live; }
    void stopLivePreview();
    void showSection(int index);
    void setCompareSaved(bool saved);

protected:
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;

signals:
    void closeRequested();
    void stateChanged();
    void saved(const QString& id);
    void duplicateRequested(const QString& id);
    void exportRequested(const QString& id);
    void renameRequested(const QString& id);
    void deleteRequested(const QString& id);

private:
    void build();
    void sync();
    void changed(const QString& property);
    Palette savedPalette() const;
    QColor noteDefault(int role, const Palette& p) const;

    QString m_editingId, m_basedOn;
    Palette m_draft, m_saved;
    QHash<int, QColor> m_draftNotes, m_savedNotes;
    GlassSettings m_draftGlass, m_savedGlass;
    std::unique_ptr<Glass> m_look;
    bool m_colorsMoved = true, m_colorsRest = true;
    void showLive();
    void syncPreview();
    void showReadability(bool atRest = false);
    bool m_live = false;
    QTimer m_liveTimer;
    QTimer m_restTimer;
    QString m_contrastShown;
    bool m_contrastBuilt = false;
    QTimer m_contrastTimer;

    QLineEdit* m_name = nullptr;
    Tag* m_status = nullptr;
    QLabel* m_subtitle = nullptr;
    Toggle* m_liveToggle = nullptr;
    Button* m_discard = nullptr;
    Button* m_saveButton = nullptr;
    IconButton* m_more = nullptr;
    SegmentedControl* m_sections = nullptr;
    QStackedWidget* m_pages = nullptr;
    SegmentedControl* m_dark = nullptr;
    ValueControl* m_radius = nullptr;
    ValueControl* m_edge = nullptr;
    IconButton* m_revertDark = nullptr;
    IconButton* m_revertRadius = nullptr;
    IconButton* m_revertEdge = nullptr;
    QHash<QString, ThemeEditorParts::ColorRow*> m_rows;
    ThemeEditorParts::Preview* m_preview = nullptr;
    SegmentedControl* m_compare = nullptr;
    QVBoxLayout* m_contrast = nullptr;
    Button* m_fix = nullptr;
    QLabel* m_derived = nullptr;
    GlassSection* m_glass = nullptr;
};
