#pragma once
#include "Page.h"
#include "ui/Theme.h"
#include "core/SheetStore.h"
#include "core/SheetDocument.h"

#include <QDialog>
#include <QHash>
#include <QPointer>
#include <QTimer>
#include <functional>
#include <memory>
#include <optional>

class Card;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QScrollArea;
class QVBoxLayout;
class QSpinBox;
class QAbstractButton;
class QHBoxLayout;
class Tag;
class Toggle;
class Button;
class IconButton;
class Dropdown;
class SegmentedControl;
class TabBar;
class GlassSection;
class KeyCap;
class KeyRecorder;
class IconView;
class RangeControl;
class ResponsiveRow;
class ResponsiveGrid;
class Tween;
class EventStrip;
class SheetEditor;
class ColorSwatch;
class StartStopButton;
class Timeline;
class StarButton;
class RollView;
class SheetDocument;
class SheetPitchButton;
class NumberField;
class SheetItem;
struct RecoveryDraft;
struct ImportResult;
struct NoteOverride;

// ---------------------------------------------------------- shared pieces
class SettingRow : public QWidget {
    Q_OBJECT
public:
    SettingRow(const QString& title, const QString& description, QWidget* control, QWidget* parent = nullptr);
    void flash();               // brief highlight so the user can spot this setting
    bool highlighted() const { return m_glow > 0.0; }
    QLabel* descriptionLabel() const { return m_description; }
    QSize minimumSizeHint() const override;   // as narrow as it gets with the control under the words
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent* e) override;
private:
    double m_glow = 0.0;
    Tween* m_tween;
    QTimer m_hold;
    QLabel *m_title, *m_description;
    QWidget* m_control;
    QBoxLayout* m_row;
};

class SettingsGroup : public QWidget {
    Q_OBJECT
public:
    explicit SettingsGroup(const QString& title, QWidget* parent = nullptr);
    void add(QWidget* row);
    Card* card() const { return m_card; }
private:
    Card* m_card;
    int m_count = 0;
};

// Visual reference of the 61-key layout, organised by octave.
// Help → Notation guide: how sheets are written, as a popup (the Sheets page shows the same reference).
class NotationGuideDialog : public QDialog {
    Q_OBJECT
public:
    explicit NotationGuideDialog(QWidget* parent = nullptr);
    static void showFor(QWidget* parent);
};

class KeyMapDialog : public QDialog {
    Q_OBJECT
public:
    explicit KeyMapDialog(QWidget* parent = nullptr);
    static void showFor(QWidget* parent);
};

// Status text shared by the sheet editors: "12 notes · 18 keys", or the first problem.
QString sheetSummary(const QString& text, bool* hasErrors = nullptr);
// "Saving…", "Saved", "Unsaved changes": the small indicator next to a sheet's name.
class SaveIndicator : public QWidget {
    Q_OBJECT
public:
    enum State { Hidden, Unsaved, Saving, Saved, Failed };
    explicit SaveIndicator(QWidget* parent = nullptr);
    void setState(State s);
    State state() const { return m_state; }
    QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent*) override;
private:
    State m_state = Hidden;
    double m_opacity = 0.0;
    Tween* m_tween;
    QTimer m_fade;
};

// ------------------------------------------------------------------ pages
class DashboardPage : public Page {
    Q_OBJECT
public:
    DashboardPage();
    void activated() override { rebuild(); }
    static QStringList allWidgets();      // keys in default order
    static QString widgetTitle(const QString& key);
    QStringList order() const { return m_order; }
    QStringList hidden() const { return m_hidden; }
    bool customizing() const { return m_customizing; }
    void setCustomizing(bool on);
    void moveWidget(const QString& key, int delta);
    void setWidgetVisible(const QString& key, bool visible);
    bool halfWidth(const QString& key) const;   // half-width sections pair up side by side
    void setHalfWidth(const QString& key, bool half);
    QStringList halfWidths() const { return m_half; }
    void setArrangement(const QStringList& order, const QStringList& hidden, const QStringList& half);   // a saved layout
    void restoreDefault();
private:
    void load();
    void save();
    void rebuild();
    QWidget* build(const QString& key);
    QWidget* frame(const QString& key, QWidget* content, QWidget* headerExtra = nullptr);
    QWidget* m_bar;
    QVBoxLayout* m_widgets;
    Button* m_customize;
    Button* m_addWidget;
    QStringList m_order, m_hidden, m_half;
    QString m_flashKey;          // the section just moved or added: briefly highlighted
    Tween* m_barTween = nullptr;
    bool m_customizing = false;
    QTimer m_rebuild;
};

class MidiImportDialog;
class Pager;

class AutoplayerPage : public Page {
    Q_OBJECT
public:
    AutoplayerPage();
    void activated() override { refresh(); }

    bool fullView() const { return m_full; }
    void setFullView(bool full);
    bool editing() const { return m_editing; }
    bool editorDirty() const;
    void openEditor();
    bool saveEditorToLibrary();   // "Save to library": asks for a name, then saves
    void finishEditing();         // "Done": apply to the session and return to the viewer
    bool cancelEditing();         // "Cancel": discard edits (asks first if they're substantial)
    void setFocusMode(bool on);   // Focus Mode: just the sheet and the playback controls
    bool focusMode() const { return m_focus; }
    void restoreDraft(const RecoveryDraft& d);
    static constexpr int kConfirmDiscardChars = 10;
    std::function<bool()> confirmDiscard;   // replaceable for tests; true = discard
    // How the name is asked for on save (replaceable for tests). Returns nullopt on cancel.
    std::function<std::optional<QString>(const QString& suggestion)> askSheetName;
    void toggle();                // Start / Stop (and cancels a scheduled start)
    void togglePause();
    void schedule(int seconds);   // start by itself after this long
    // Import MIDI: pick a file, convert it, save it to the library and load it here.
    void importMidi(const QString& path = {});
    // Runs the MIDI import dialog and returns the new sheet's id ("" = cancelled). Replaceable for tests.
    std::function<QString(MidiImportDialog&)> runMidiImport;
    // Files dropped on the page: MIDI and text sheets are imported into the library and loaded.
    void importDropped(const QStringList& paths);

protected:
    void resizeEvent(QResizeEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    void showEvent(QShowEvent* e) override;      // shown again: catches up with what it missed while hidden
    void applyLayout(bool animate);                          // Standard or Side by side, at the window's width
    void showSessionTab(int i, bool animate);
    void refresh();
    void refreshSheets();
    void refreshTargets();
    void refreshKeys();
    void refreshProfiles();
    void updateLayout();
    void validateEditor();
    void showCurrentNote();
    void syncFullText();
    void setViewerHeight(double h);
    int fullHeight() const;
    void noteMenu(int index, const QPoint& globalPos);
    void stashRecovery();
    void refreshPresets();
    void scheduleMenu();

    ResponsiveRow* m_row;
    QWidget* m_session;
    Tag* m_state;
    QWidget* m_keyCaps;
    QWidget* m_keyBox;
    QLabel* m_sheetName;
    QLabel* m_sheetMeta;
    SegmentedControl* m_viewMode;
    Button* m_editButton;
    Button* m_focusButton;
    QWidget* m_toolbar;
    QWidget* m_viewer;            // holds the Partial strip or the Full view; height animates
    EventStrip* m_strip;
    SheetEditor* m_fullView;
    Tween* m_viewerTween;
    double m_viewerHeight = 0;
    double m_animFrom = 0, m_animTo = 0;
    QWidget* m_editorPanel;
    SheetEditor* m_editor;
    QLabel* m_editorStatus;
    QString m_cleanNote;
    QTimer m_cleanTimer;
    Timeline* m_timeline;
    QLabel* m_position;
    QLabel* m_elapsed;
    StartStopButton* m_startStop;
    Button* m_pause;
    IconButton* m_restart;
    Button* m_loopButton;
    Button* m_loopStart;
    Button* m_loopEnd;
    IconButton* m_loopClear;
    QLabel* m_loopLabel;
    QLabel* m_hint;
    SegmentedControl* m_mode;
    QWidget* m_targetBox;
    Dropdown* m_sheets;
    Dropdown* m_target;
    Dropdown* m_profile;
    QLabel* m_profileNote;
    QLabel* m_targetNote;
    Toggle* m_background = nullptr;   // keep playing while the target window isn't in front
    RangeControl* m_transpose;
    RangeControl* m_octave;
    QLabel* m_pitchNote;
    QLabel* m_restartNote;
    QWidget* m_exitFocus;
    SegmentedControl* m_playMode;
    SegmentedControl* m_timingMode = nullptr;
    Button* m_importMidi = nullptr;
    Button* m_resume;
    QLabel* m_keyTitle;
    QLabel* m_humanizerNote;
    Dropdown* m_preset = nullptr;
    QStringList m_presetIds;
    QSpinBox* m_speed = nullptr;
    Button* m_speedReset = nullptr;
    QSpinBox* m_bpm = nullptr;
    QLabel* m_bpmLabel = nullptr;
    Button* m_schedule = nullptr;
    bool m_stale = false;                        // playback moved on while the page was hidden
    Button* m_scheduling = nullptr;          // Automatic: scheduling on or off
    SegmentedControl* m_layoutChoice = nullptr; // Side by side (the default) or Standard
    TabBar* m_sessionTabs = nullptr;         // Playing, Sound, Sheet, Target
    Toggle* m_autoResume = nullptr;
    QAbstractButton* m_stayPaused = nullptr;
    class QStackedWidget* m_sessionPages = nullptr;
    QWidget* m_tempoRow = nullptr;   // Tempo, under Speed (Automatic)
    QWidget* m_playerColumn = nullptr;
    Button* m_holdToRun = nullptr;          // Session › Playing: play only while the pause key is held (not in Natural)
    QWidget* m_holdRow = nullptr;
    SegmentedControl* m_pressMode = nullptr;   // Hold / Instant press
    IconButton* m_naturalSettings = nullptr;   // Natural: opens Note Configuration › Natural
    Button* m_skip = nullptr;                  // Natural: pass over the note you're on
    QLabel* m_heard = nullptr;                 // Natural, any keys: what shhh heard you play
    QLabel* m_naturalStats = nullptr;          // Natural: right · wrong · assisted · skipped
    QWidget* m_anyKeysRow = nullptr;           // Manual: play with any keys
    Toggle* m_anyKeys = nullptr;
    void refreshHeard();
    QWidget* m_dropHint = nullptr;
    QStringList m_sheetIds;
    QStringList m_profileIds;
    QStringList m_targetExes, m_targetTitles;
    QList<KeyCap*> m_caps;
    QTimer m_flash;
    QTimer m_validate;
    QTimer m_tick;
    QTimer m_recovery;
    QString m_lastNotice;
    qint64 m_lastNoticeAt = 0;
    bool m_full = false;
    bool m_editing = false;
    bool m_focus = false;
};

struct CatalogSheet;
// The Sheet Library: ready-made sheets from packs (see core/SheetCatalog.h), browsed by
// category, searched, filtered and sorted; added to your own Sheets when you want one.
class LibraryPage : public Page {
    Q_OBJECT
public:
    LibraryPage();
    void activated() override;
    void setQuery(const QString& q);
    void setCategory(const QString& key);   // all, popular, recent, or a category name
    void setLevelFilter(int level);         // -1: any
    void setSortBy(const QString& sort);    // Popularity, Title, Composer, Difficulty, Duration, Recently added
    void setGridView(bool grid);
    bool gridView() const { return m_grid; }
    QStringList visibleIds() const;         // every sheet the category, search and filters let through, in order
    // Pages: 7 sheets a page by default (the size is set on the page, and kept).
    Pager* pager() const { return m_pager; }
    QStringList pageIds() const;            // the sheets on the page shown
    void showPageOf(const QString& id);     // the page that has this sheet
    void preview(const QString& id);        // the sheet's details and notation, with Add and Play
    QString addToMySheets(const QString& id);
    bool playNow(const QString& id);
private:
    QVector<const CatalogSheet*> shown() const;
    QWidget* card(const CatalogSheet& s, bool grid);
    void rebuild();
    void filtersChanged();                  // a new search, category, difficulty or sort: back to page 1
    void packsMenu();
    Pager* m_pager = nullptr;
    QWidget* m_chips;
    QHash<QString, QAbstractButton*> m_chipButtons;
    QLineEdit* m_search;
    Dropdown* m_level;
    Dropdown* m_sort;
    SegmentedControl* m_viewToggle;
    QLabel* m_count;
    ResponsiveGrid* m_gridHost;
    QVBoxLayout* m_list;
    QWidget* m_listHost;
    Card* m_empty;
    QLabel* m_emptyText;
    QLabel* m_sources;
    Button* m_packsButton;
    QString m_category = QStringLiteral("all");
    QString m_query;
    bool m_grid = true;
    QTimer m_rebuild;
};

class NoteWorkspace;
class SheetsPage : public Page {
    Q_OBJECT
public:
    enum class Sort { Name, Added, Opened, Modified, Custom };   // Custom: your own order (moving sheets between pages)
    SheetsPage();
    void activated() override;

    // Library
    void setQuery(const QString& q);
    void setSort(Sort s);
    void setFilter(const QString& filter);         // "all", "favorites", "recent", "imported" or a collection id
    void setGridView(bool grid);
    bool gridView() const { return m_grid; }
    QStringList visibleIds() const { return m_visible; }   // every sheet search and filter let through, in order (all pages)
    // Pages: 7 sheets a page by default (the size is set under the list, and kept).
    Pager* pager() const { return m_pager; }
    QStringList pageIds() const;                   // the sheets on the page shown
    void showPageOf(const QString& id);            // the page that has this sheet
    // The selected sheet (the picked ones, while picking) to the end of the page before, or the
    // start of the page after. The list keeps Your order from then on. False when it can't move.
    bool moveToPage(int direction);
    QStringList customOrder() const;               // Your order: every sheet id
    // Picking several sheets, to delete them at once (with a confirmation first).
    void setPicking(bool on);
    bool picking() const { return m_picking; }
    void togglePicked(const QString& id);
    void pickAllVisible();
    QStringList pickedIds() const;
    int deletePicked();                            // asks first; returns how many were deleted
    std::function<bool(const QStringList& names)> confirmDeleteMany;   // replaceable for tests; true = delete

    // The open sheet
    QString currentId() const { return m_id; }
    void openSheet(const QString& id);             // shows it read-only
    void newSheet();
    void importFiles(const QStringList& paths = {}); // empty: ask with a file dialog
    bool isDirty() const { return m_dirty; }
    bool editing() const { return m_editing; }
    bool beginEdit();                              // explicit Edit (false if another window is editing it)
    bool saveEdit();                               // Save: validates, stores, returns to viewing
    void cancelEdit();                             // Cancel: back to how it was when editing began
    void showTab(int tab);                         // 0 Sheet, 1 Details, 2 History
    void restoreDraft(const RecoveryDraft& d);
    SaveIndicator* saveIndicator() const { return m_saveState; }
    void flushAutoSave();                          // save pending auto-save edits now
    std::function<bool()> confirmCancel;           // replaceable for tests; true = discard
    // Editing views of the same sheet: Visual (the Visual Viewer's note view), Text (a plain
    // text editor with syntax colors) and Interactive text (the same text, whose notes, chords
    // and runs can be dragged and right-clicked).
    enum class EditMode { Visual, Text, InteractiveText };
    EditMode editMode() const;
    void setEditMode(EditMode mode);
    bool visualMode() const;
    void setVisualMode(bool visual);              // Visual, or back to the text view used last
    bool dropNotes(int fromTextPos, int toTextPos);   // Interactive text: the dragged notes land here
    NoteWorkspace* visualEditor() const { return m_visual; }
    SheetPitchButton* pitchButton() const { return m_pitch; }
    SheetEditor* textEditor() const { return m_editor; }
    SheetDocument* document() const { return m_doc; }
    void editNote(const QString& sheetId, int index);   // open the sheet for editing, this note selected
    QStringList noteActions(int textPos);           // what the note menu offers for the note at this text position
    bool runNoteAction(int textPos, const QString& action);   // as if chosen from that menu
    QString saveAsNew(const SheetMeta& meta);       // Save as: the edits become a new sheet; returns its id
    std::function<std::optional<QString>(const QString& title, const QString& label, const QString& value)> askValue;   // replaceable for tests

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
public:
    // Text dropped here (or on the editor, from somewhere else): the sheet recognized in it is
    // added to the library and opened. Returns its id; "" when the text isn't a sheet (said why).
    QString dropText(const QString& text);

private:
    bool confirmDiscard();          // false = user cancelled
    void rebuildList();
    void rebuildFilters();
    void syncFromStore();
    void loadDraft(const QString& id, const QString& name, const QString& text, bool dirty, bool editing);
    void setEditing(bool on);
    void validate();
    void setDirty(bool dirty);
    void updateDirty();
    void jumpToIssue();
    void showClean(int removed);
    void autoSave();
    void refreshDetails();
    void saveDetails();
    void refreshVersions();
    void showVersion(int row);
    void showImportResults(const QVector<ImportResult>& results);
    void stashRecovery();
    void syncDoc();                 // typed text into the working copy
    void syncEditor();              // the working copy's text into the editor
    int playedIndexAt(int textPos) const;
    QList<int> notesForAction(int textPos) const;   // the note clicked, or every note in the text selection
    void showNoteMenu(int textPos, const QPoint& globalPos);
    struct NoteAction { QString name, icon, group; std::function<bool()> run; bool destructive = false; };
    QVector<NoteAction> buildNoteActions(int textPos);
    void finishEditing();           // stop editing without saving or asking

    // library
    QLineEdit* m_search;
    Dropdown* m_filter;
    Dropdown* m_sortBox;
    SegmentedControl* m_viewToggle;
    QVBoxLayout* m_list;
    QWidget* m_listHost;
    ResponsiveGrid* m_gridHost;
    QLabel* m_count;
    QWidget* m_dropHint;
    Card* m_importCard;
    QVBoxLayout* m_importRows;
    QStringList m_filterKeys;
    QStringList m_visible;
    QLabel* m_duration = nullptr;              // Details: how long the sheet plays
    bool m_picking = false;
    QStringList m_picked;                          // in the order they were picked
    QAbstractButton* m_pickButton = nullptr;
    QWidget* m_pickBar = nullptr;
    QLabel* m_pickCount = nullptr;
    QAbstractButton* m_pickDelete = nullptr;
    QString m_query, m_filterKey = QStringLiteral("all");
    Pager* m_pager = nullptr;
    QAbstractButton* m_movePrev = nullptr;
    QAbstractButton* m_moveNext = nullptr;
    void refreshMoveButtons();
    Sort m_sort = Sort::Name;
    bool m_grid = false;
    // detail
    QLineEdit* m_name;
    StarButton* m_star;
    SaveIndicator* m_saveState;
    Tag* m_mode;
    SegmentedControl* m_tabs;
    QWidget* m_tabSheet;
    QWidget* m_tabDetails;
    QWidget* m_tabHistory;
    SheetEditor* m_editor;
    IconView* m_statusIcon;
    QLabel* m_status;
    Button* m_show;
    QWidget* m_viewActions;
    QWidget* m_editActions;
    QWidget* m_editBar = nullptr;
    SegmentedControl* m_editView = nullptr;
    QLabel* m_dropText = nullptr;                  // what dropping here does (files or text)
    Button* m_clickMenu = nullptr;
    SheetPitchButton* m_pitch = nullptr;     // Transpose sheet, while editing
    EditMode m_textMode = EditMode::Text;          // the text view used last
    QLabel* m_detailsHint = nullptr;
    NoteWorkspace* m_visual = nullptr;
    SheetDocument* m_doc = nullptr;
    DocState m_editBase;        // the working copy when editing began (Cancel puts it back)
    bool m_docSaved = false;    // visual edits reached the library (auto-save) during this edit
    bool m_syncingEditor = false;
    // details tab
    QPlainTextEdit* m_description;
    QLineEdit* m_author;
    QLineEdit* m_tags;
    QLabel* m_thumb;
    Button* m_removeThumb;
    QLabel* m_facts;
    QLabel* m_collectionChips;
    // history tab
    QVBoxLayout* m_versionList;
    SheetEditor* m_compareOld;
    SheetEditor* m_compareNew;
    QLabel* m_compareTitle;
    Button* m_restoreVersion;
    QWidget* m_compareBox;
    QString m_versionId;

    QString m_id;              // empty while editing a new, unsaved sheet
    QString m_baseName, m_baseText; // what was loaded / when editing began
    bool m_dirty = false;
    bool m_editing = false;
    bool m_loading = false;
    int m_issuePos = -1;
    QString m_cleanNote;
    QTimer m_cleanTimer;
    QTimer m_validate;
    QTimer m_autoSave;
    QTimer m_recovery;
    QTimer m_rebuild;
};

class CollectionsPage : public Page {
    Q_OBJECT
public:
    CollectionsPage();
    void activated() override { rebuild(); }
    QString currentId() const { return m_current; }
    void select(const QString& id);
    QString createCollection(const QString& name = {});   // empty: ask for a name
    // Search: collections by name or by the sheets in them, and the sheets shown.
    void setQuery(const QString& q);
    QStringList visibleCollections() const { return m_visibleCollections; }
    QStringList visibleSheets() const { return m_visibleSheets; }
private:
    void rebuild();
    void rebuildSheets();
    void addSheets();
    bool sheetMatches(const SheetEntry& e) const;
    QLineEdit* m_search;
    QLabel* m_searchCount = nullptr;
    QString m_query;
    QStringList m_visibleCollections, m_visibleSheets;
    QVBoxLayout* m_collections;
    QVBoxLayout* m_sheets;
    QLabel* m_title;
    QLabel* m_meta;
    QWidget* m_actions;
    Button* m_add;
    QString m_current;
    QTimer m_rebuild;
};

class HistoryPage : public Page {
    Q_OBJECT
public:
    HistoryPage();
    void activated() override { rebuild(); }
    void setQuery(const QString& q);
    void setSheetFilter(const QString& sheetKey);      // empty = all
    int shownCount() const { return m_shown; }
private:
    void rebuild();
    QLineEdit* m_search;
    Dropdown* m_sheet;
    Dropdown* m_sort;
    Button* m_clear;
    QVBoxLayout* m_list;
    QLabel* m_count;
    QStringList m_sheetKeys;
    QString m_query, m_sheetFilter;
    int m_limit = 100;
    int m_shown = 0;
    QTimer m_rebuild;
};

class StatisticsPage : public Page {
    Q_OBJECT
public:
    StatisticsPage();
    void activated() override { rebuild(); }
private:
    void rebuild();
    void buildAnalysis();
    QVBoxLayout* m_content;
    QTimer m_rebuild;
};

// Themes: pick one; make, edit, rename, duplicate, import, export and delete your own; note
// colors and motion. It lives in Settings → Themes & Appearance. While the theme editor is open
// it takes the place of the gallery.
class ThemeEditor;
class ThemesPage : public QWidget {
    Q_OBJECT
public:
    ThemesPage(QWidget* parent = nullptr);
    QWidget* syntaxSection() const { return m_syntax; }
    GlassSection* glassSection() const { return m_glass; }
    ThemeEditor* editor() const { return m_editor; }
    void editTheme(const QString& id);    // your own: edit it; any other (or empty): a new theme from it
    bool creatorOpen() const;
    void closeCreator();                  // closes the editor as it is (unsaved changes are dropped)
    bool canCloseEditor();                // asks about unsaved changes first: Save, Discard or Cancel
    bool editorDirty() const;
    bool saveCreator(bool use);           // saves and closes
    void setDraftColor(const QString& token, const QColor& c);   // for tests
    void setDraftName(const QString& name);
    void setDraftNoteColor(int role, const QColor& c);             // for tests
    bool deleteTheme(const QString& id, bool ask = true);         // user themes only; the active one falls back to Midnight
    bool renameTheme(const QString& id, const QString& name = {}); // empty name: asks
    QString duplicateTheme(const QString& id);
    // Theme files (.shhhtheme): export one, import some (each checked first; a name you already
    // use asks whether to replace that theme or keep both). Returns the imported themes' ids.
    bool exportTheme(const QString& id, const QString& path = {}); // empty path: asks where
    QStringList importThemeFiles(const QStringList& paths = {});   // empty: asks which
    // Replaceable for tests. askUnsaved: 0 Save, 1 Discard, 2 Cancel. askImportConflict: 0 Replace, 1 Keep both, 2 Skip.
    std::function<int(const QString& themeName)> askUnsaved;
    std::function<int(const QString& themeName)> askImportConflict;
protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    void hideEvent(QHideEvent* e) override;
private:
    void rebuildCards();
    void showEditor(bool on);
    void reveal(QWidget* w);              // scrolls the Settings page to it
    QVBoxLayout* m_body;
    QWidget* m_syntax = nullptr;
    QWidget* m_gallery = nullptr;
    QWidget* m_motion = nullptr;
    GlassSection* m_glass = nullptr;
    QWidget* m_dropHint = nullptr;
    QLabel* m_count = nullptr;
    ResponsiveGrid* m_grid;
    ThemeEditor* m_editor = nullptr;
};

class SettingsPage : public Page {
    Q_OBJECT
public:
    SettingsPage();
    ~SettingsPage() override;
    void reveal(const QString& setting);  // scroll to a setting and highlight it (switching category if needed)
    SettingRow* triggerRow() const { return m_triggerRow; }
    SettingRow* pauseRow() const { return m_pauseRow; }
    // Categories: Playback, Key Repeater, Humanizer, Visual Viewer, Sheet Editing, Keyboard
    // Shortcuts, Themes & Appearance, Configurations, Workspace, History, Application. The navigator on
    // the left shows one at a time (it stays in view while the page scrolls).
    static QStringList categoryKeys();
    void showCategory(const QString& key);
    QString category() const { return m_category; }
    QString categoryOf(QWidget* w) const;   // the category a setting is in
    ThemesPage* themes() const { return m_themes; }
protected:
    void resizeEvent(QResizeEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
private:
    void place(const QString& category, QWidget* group);
    void rebuildLayouts();
    void rebuildSheetConfig();
    QHash<QString, QWidget*> m_categories;
    QHash<QString, QAbstractButton*> m_chips;
    QWidget* m_categoryHost = nullptr;
    QWidget* m_navSlot = nullptr;
    QHBoxLayout* m_navFrame = nullptr;   // the navigator and the category beside it
    QWidget* m_nav = nullptr;
    ThemesPage* m_themes = nullptr;
    void placeNav();
    QString m_category = QStringLiteral("playback");
    SettingRow* m_pauseRow = nullptr;
    QVBoxLayout* m_layoutList = nullptr;
    SettingRow* m_sheetConfigRow = nullptr;
    Button* m_sheetKeep = nullptr;
    Button* m_sheetForget = nullptr;
    Dropdown* m_newSheetDefaults = nullptr;
    QStringList m_defaultsKeys;
    QTimer m_rebuildSoon;
    void rebuildBackups();
    void rebuildExtensions();
    void rebuildProfiles();
    void rebuildPresets();
    void rebuildRepeaterKeys();
    SettingRow* m_triggerRow;
    QVBoxLayout* m_presetList = nullptr;
    QWidget* m_repeaterKeys = nullptr;
    QList<QWidget*> m_repeaterRows;
    SettingRow* m_restartRow;
    QHash<QString, QWidget*> m_anchors;
    QVBoxLayout* m_backupList;
    QVBoxLayout* m_extensionList;
    QVBoxLayout* m_profileList;
    QWidget* m_profileEditor;
    std::function<void(const QString&)> m_restore;
};

// The sheet as an interactive note view: select notes, see and set their timing, bookmark,
// loop, inspect. Shares its position with every other view through the Autoplayer.
class NoteWorkspace;
// The playing sheet's notes on a time line: a NoteWorkspace on the live document, with the
// playback controls. Opens in View; Edit changes notes and saves as you go.
class ViewerPage : public Page {
    Q_OBJECT
public:
    ViewerPage();
    void activated() override;
    NoteWorkspace* workspace() const { return m_workspace; }
private:
    NoteWorkspace* m_workspace;
};

// Piano Visualizer: the loaded sheet on a piano of its own — each key lit while its note sounds,
// the coming notes falling onto the keys, the names of the sounding notes along the bottom —
// following playback (or a preview of its own that plays on the pianos only, heard or not), at
// the tempo set here. Beside it, every setting of how the keys look and move: the key style, their
// colors, the glow, the motion. The Piano floaters share them — a change here shows there at once.
class PianoKeyboard;
class PianoVisualizerPage : public Page {
    Q_OBJECT
public:
    PianoVisualizerPage();
    void activated() override;
    PianoKeyboard* piano() const { return m_piano; }
    QString nowPlaying() const;          // the line under the keys: the note playing and its keys' names
private:
    void refreshTransport();
    void refreshNow();
    QWidget* buildSettings();
    PianoKeyboard* m_piano = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_where = nullptr;
    QLabel* m_now = nullptr;
    Button* m_start = nullptr;
    Button* m_pause = nullptr;
    Button* m_preview = nullptr;
    Button* m_sound = nullptr;
    NumberField* m_bpm = nullptr;
    QLabel* m_bpmLabel = nullptr;
    QLabel* m_speed = nullptr;
    Button* m_speedReset = nullptr;
    QTimer* m_nowTimer = nullptr;        // the line under the keys, at most every 60 ms
    QVector<std::function<void()>> m_syncs;   // the settings shown, made to match the saved ones
};

// Note Configuration: a tab for each playback mode — Manual and Automatic, each with its own
// profiles and timing settings, and Natural (playing the sheet yourself, Note Assist).
class HumanizerPage : public Page {
    Q_OBJECT
public:
    HumanizerPage();
    ~HumanizerPage() override;
    void activated() override;
    bool showingAutomatic() const;
    bool showingNaturalMode() const;       // the Natural tab
    void showAutomatic(bool automatic);    // the Manual or the Automatic tab
    void showNaturalMode();                // the Natural tab
    void showNatural();                    // brings the Humanization panel (Manual and Automatic tabs) into view
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
