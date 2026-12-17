#pragma once
#include "ui/Theme.h"

#include <QHash>
#include <QTimer>
#include <QWidget>
#include <functional>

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

// The theme editor: a workspace of its own inside Settings › Themes & Appearance.
//
//   header      the theme's name, whether it has unsaved changes, and Save / Save as / Discard
//   sections    Colors (basic, then Advanced), Interface (dark or light, corner roundness, card
//               edge highlight) and Note colors — every property with its own revert — and Glass,
//               which every theme shares (GlassSection): applied at once, not part of the theme
//   preview     a picture of shhh in the theme, to compare with the saved one; "Live in app"
//               shows the unsaved theme on the real app while editing (nothing is saved by it)
//
// A built-in or extension theme is never changed: editing one starts a new theme of your own
// from it. Note colors are saved with the theme (SyntaxColors' per-theme colors).
class ThemeEditor : public QWidget {
    Q_OBJECT
public:
    explicit ThemeEditor(QWidget* parent = nullptr);
    ~ThemeEditor() override;

    // A theme of your own is edited; any other (or none: the one in use) starts a new theme from it.
    void open(const QString& id);
    QString editingId() const { return m_editingId; }   // empty until a new theme is saved
    bool isNew() const { return m_editingId.isEmpty(); }
    QString basedOnName() const { return m_basedOn; }
    bool dirty() const;
    const Palette& draft() const { return m_draft; }
    const QHash<int, QColor>& draftNotes() const { return m_draftNotes; }
    bool modified(const QString& property) const;   // a token key, "note:<role>", "dark", "radius", "edgeLight", "name"

    void setName(const QString& name);
    void setColor(const QString& token, const QColor& c);
    void setNoteColor(int role, const QColor& c);   // invalid: the theme's default
    void setDark(bool dark);
    void setRadius(double radius);                  // 0.4–1.6
    void setEdgeLight(double strength);             // 0–0.12
    void revert(const QString& property);           // back to the saved value
    void discardChanges();                          // everything back to the saved theme
    void fixContrast();

    // Saving. A low-contrast theme asks first (confirmLowContrast). save() creates the theme the
    // first time, then updates it; saveAs() always makes a new one and edits that from then on.
    bool save(bool use, QString* error = nullptr);
    bool saveAs(const QString& name, QString* error = nullptr);
    std::function<bool(int issues)> confirmLowContrast;
    std::function<std::optional<QString>(const QString& suggestion)> askSaveAsName;   // replaceable for tests

    void setLivePreview(bool on);
    bool livePreview() const { return m_live; }
    void stopLivePreview();                         // ends it without changing the setting shown
    void showSection(int index);                    // 0 Colors, 1 Interface, 2 Note colors, 3 Glass
    void setCompareSaved(bool saved);               // the preview shows the saved theme

signals:
    void closeRequested();                          // Back: the page asks about unsaved changes
    void stateChanged();
    void saved(const QString& id);
    void duplicateRequested(const QString& id);
    void exportRequested(const QString& id);
    void renameRequested(const QString& id);
    void deleteRequested(const QString& id);

private:
    void build();
    void sync();                                    // every control from the draft
    void changed(const QString& property);          // after an edit: feedback, state, live preview
    Palette savedPalette() const;
    QColor noteDefault(int role, const Palette& p) const;

    QString m_editingId, m_basedOn;
    Palette m_draft, m_saved;
    QHash<int, QColor> m_draftNotes, m_savedNotes;
    void showLive();                                // the draft on the app: lightly now, in full once it rests
    void syncPreview();
    void showReadability(bool atRest = false);
    bool m_live = false;
    QTimer m_liveTimer;                             // the next light step (a drag's many changes: one a frame)
    QTimer m_restTimer;                             // the full restyling, once changes pause
    QString m_contrastShown;                        // the readability list, as it's on screen
    bool m_contrastBuilt = false;
    QTimer m_contrastTimer;                         // the list again, once changes pause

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
    QHash<QString, ThemeEditorParts::ColorRow*> m_rows;   // token key or "note:<role>"
    ThemeEditorParts::Preview* m_preview = nullptr;
    SegmentedControl* m_compare = nullptr;
    QVBoxLayout* m_contrast = nullptr;
    Button* m_fix = nullptr;
    QLabel* m_derived = nullptr;
    GlassSection* m_glass = nullptr;
};
