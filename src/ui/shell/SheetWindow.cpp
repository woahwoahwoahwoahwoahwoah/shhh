#include "SheetWindow.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Preferences.h"
#include "core/Recovery.h"
#include "core/OctaveMarks.h"
#include "core/SheetStore.h"
#include "core/humanize/Studio.h"
#include "ui/AppShortcuts.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/pages/Pages.h"

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QShortcut>
#include <QStyle>

SheetWindow::SheetWindow(const QString& sheetId) : QWidget(nullptr, Qt::Window), m_id(sheetId) {
    setAttribute(Qt::WA_DeleteOnClose);
    setObjectName("Root");
    setWindowIcon(QIcon(Logo::appIcon(256)));
    resize(760, 680);
    setMinimumSize(520, 420);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(20, 18, 20, 18);
    v->setSpacing(12);

    auto* head = new QHBoxLayout;
    head->setSpacing(8);
    m_name = new QLineEdit;
    m_name->setAccessibleName("Sheet name");
    m_name->setMaxLength(80);
    m_name->setFont(uiFont(16, QFont::DemiBold));
    head->addWidget(m_name, 1);
    m_saveState = new SaveIndicator;
    head->addWidget(m_saveState);
    m_mode = new Tag("Read-only", Tag::Neutral);
    head->addWidget(m_mode);
    m_star = new StarButton(sheetId, 30);
    head->addWidget(m_star);
    v->addLayout(head);
    m_lock = makeLabel("", 12, QFont::Normal, "3", true);
    m_lock->hide();
    v->addWidget(m_lock);

    m_editor = new SheetEditor;
    m_editor->followOctaveMarks([this] {
        const SheetEntry* e = SheetStore::instance().find(m_id);
        return e ? OctaveMarks::forStored(m_editor->toPlainText(), e->timing, OctaveMarks::Context::forSheet(m_id)) : QVector<QPair<int, int>>{};
    });
    v->addWidget(m_editor, 1);
    m_status = makeLabel("", 12, QFont::Normal, "2", true);
    v->addWidget(m_status);

    m_view = new QWidget;
    auto* vh = new QHBoxLayout(m_view);
    vh->setContentsMargins(0, 0, 0, 0);
    vh->setSpacing(8);
    auto* main = new Button("Show in shhh", "arrow-up-right", Button::Ghost);
    connect(main, &QAbstractButton::clicked, this, [this] {
        navigateTo("sheets");
        emit Bus::instance().openSheet(m_id);
    });
    vh->addWidget(main);
    vh->addStretch();
    auto* edit = new Button("Edit", "pen", Button::Secondary);
    connect(edit, &QAbstractButton::clicked, this, [this] { beginEdit(); });
    auto* load = new Button("Load into Autoplayer", "play", Button::Primary);
    connect(load, &QAbstractButton::clicked, this, [this] { Library::loadIntoAutoplayer(m_id, this); });
    vh->addWidget(edit);
    vh->addWidget(load);
    v->addWidget(m_view);

    m_edit = new QWidget;
    auto* eh = new QHBoxLayout(m_edit);
    eh->setContentsMargins(0, 0, 0, 0);
    eh->setSpacing(8);
    eh->addStretch();
    auto* cancel = new Button("Cancel", {}, Button::Ghost);
    connect(cancel, &QAbstractButton::clicked, this, &SheetWindow::cancel);
    auto* saveBtn = new Button("Save", "save", Button::Primary);
    connect(saveBtn, &QAbstractButton::clicked, this, [this] { if (save()) toast("Sheet saved", "save"); });
    eh->addWidget(cancel);
    eh->addWidget(saveBtn);
    v->addWidget(m_edit);
    AppShortcuts::instance().bind("save", this, Qt::WindowShortcut, [this] { if (m_editing && save()) toast("Sheet saved", "save"); });

    m_autoSave.setSingleShot(true);
    m_autoSave.setInterval(1200);
    connect(&m_autoSave, &QTimer::timeout, this, &SheetWindow::autoSave);
    m_recovery.setSingleShot(true);
    m_recovery.setInterval(800);
    connect(&m_recovery, &QTimer::timeout, this, [this] {
        const SheetEntry* e = SheetStore::instance().find(m_id);
        RecoveryDraft d;
        d.key = "window-" + m_id;
        d.sheetId = m_id;
        d.name = m_name->text();
        d.text = m_editor->toPlainText();
        d.baseText = e ? e->text : QString();
        d.source = QStringLiteral("a sheet window");
        if (isDirty()) Recovery::instance().stash(d);
        else Recovery::instance().drop(d.key);
    });
    auto edited = [this] {
        if (m_loading || !m_editing) return;
        refreshStatus();
        m_recovery.start();
        if (Preferences::instance().autoSave()) { m_saveState->setState(SaveIndicator::Saving); m_autoSave.start(); }
        else m_saveState->setState(isDirty() ? SaveIndicator::Unsaved : SaveIndicator::Hidden);
    };
    connect(m_editor, &QPlainTextEdit::textChanged, this, edited);
    connect(m_name, &QLineEdit::textEdited, this, edited);
    connect(&SheetStore::instance(), &SheetStore::changed, this, &SheetWindow::sync);
    connect(&Theme::instance(), &Theme::changed, this, [this] { applyNativeTitleBar(this); });
    askOnClose = [this] {
        QMessageBox box(QMessageBox::Question, "Unsaved changes", QStringLiteral("Save changes to “%1”?").arg(m_name->text()),
                        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
        applyNativeTitleBar(&box);
        const int r = box.exec();
        return r == QMessageBox::Save ? 0 : r == QMessageBox::Discard ? 1 : 2;
    };
    setEditing(false);
    sync();
}

SheetWindow::~SheetWindow() {
    SheetStore::instance().releaseEdit(m_id, this);
}

void SheetWindow::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    applyNativeTitleBar(this);
}

bool SheetWindow::isDirty() const {
    const SheetEntry* e = SheetStore::instance().find(m_id);
    return m_editing && e && (m_editor->toPlainText() != e->text || m_name->text().simplified() != e->name);
}

void SheetWindow::sync() {
    const SheetEntry* e = SheetStore::instance().find(m_id);
    if (!e) {
        Recovery::instance().drop("window-" + m_id);
        m_editing = false;
        close();
        return;
    }
    setWindowTitle(QStringLiteral("%1 - shhh").arg(e->name));
    if (!m_editing && (m_editor->toPlainText() != e->text || m_name->text() != e->name)) {
        m_loading = true;
        m_name->setText(e->name);
        m_editor->setPlainText(e->text);
        m_loading = false;
    }
    QObject* holder = SheetStore::instance().editor(m_id);
    m_lock->setVisible(!m_editing && holder && holder != this);
    m_lock->setText("Being edited elsewhere in shhh. This window shows the saved sheet and follows its changes.");
    refreshStatus();
}

void SheetWindow::refreshStatus() {
    m_status->setText(sheetSummary(m_editor->toPlainText()));
}

void SheetWindow::setEditing(bool on) {
    m_editing = on;
    m_editor->setViewer(!on);
    m_name->setReadOnly(!on);
    m_name->setFocusPolicy(on ? Qt::StrongFocus : Qt::ClickFocus);
    m_name->style()->unpolish(m_name);
    m_name->style()->polish(m_name);
    m_mode->setText(on ? "Editing" : "Read-only");
    m_mode->setTone(on ? Tag::Accent : Tag::Neutral);
    m_view->setVisible(!on);
    m_edit->setVisible(on);
}

bool SheetWindow::beginEdit() {
    if (m_editing) return true;
    if (!SheetStore::instance().claimEdit(m_id, this)) {
        if (SheetStore::instance().editor(m_id) == &Humanize::Studio::instance()) {
            notifyInfo("shhh is humanizing this sheet. Try again in a moment", "wand");
            return false;
        }
        m_lock->show();
        notifyInfo("This sheet is being edited elsewhere: finish there first", "window");
        return false;
    }
    const SheetEntry* e = SheetStore::instance().find(m_id);
    if (!e) return false;
    m_baseText = e->text;
    m_baseName = e->name;
    m_lock->hide();
    setEditing(true);
    m_saveState->setState(SaveIndicator::Hidden);
    m_editor->setFocus();
    return true;
}

void SheetWindow::autoSave() {
    if (!m_editing || !Preferences::instance().autoSave()) return;
    const QString name = m_name->text().simplified();
    if (name.isEmpty()) { m_saveState->setState(SaveIndicator::Unsaved); return; }
    if (!isDirty()) { m_saveState->setState(SaveIndicator::Saved); return; }
    QString err;
    if (!SheetStore::instance().update(m_id, name, m_editor->toPlainText(), &err)) {
        m_saveState->setState(SaveIndicator::Failed);
        notifyError(err);
        return;
    }
    Autoplayer::instance().reloadIfCurrent(m_id);
    Recovery::instance().drop("window-" + m_id);
    m_saveState->setState(SaveIndicator::Saved);
}

bool SheetWindow::save() {
    if (!m_editing) return true;
    m_autoSave.stop();
    const QString name = m_name->text().simplified();
    if (name.isEmpty()) { notifyInfo("Give the sheet a name"); m_name->setFocus(); return false; }
    QString err;
    if (!SheetStore::instance().update(m_id, name, m_editor->toPlainText(), &err)) { notifyError(err); return false; }
    Autoplayer::instance().reloadIfCurrent(m_id);
    Recovery::instance().drop("window-" + m_id);
    SheetStore::instance().releaseEdit(m_id, this);
    setEditing(false);
    m_saveState->setState(SaveIndicator::Saved);
    sync();
    return true;
}

void SheetWindow::cancel() {
    if (!m_editing) return;
    m_autoSave.stop();
    const SheetEntry* e = SheetStore::instance().find(m_id);
    if (e && (e->text != m_baseText || e->name != m_baseName)) {
        SheetStore::instance().saveVersion(m_id, QStringLiteral("Before cancelling"));
        SheetStore::instance().update(m_id, m_baseName, m_baseText);
        Autoplayer::instance().reloadIfCurrent(m_id);
    }
    Recovery::instance().drop("window-" + m_id);
    SheetStore::instance().releaseEdit(m_id, this);
    setEditing(false);
    m_saveState->setState(SaveIndicator::Hidden);
    m_loading = true;
    if ((e = SheetStore::instance().find(m_id))) {
        m_name->setText(e->name);
        m_editor->setPlainText(e->text);
    }
    m_loading = false;
    sync();
}

void SheetWindow::closeEvent(QCloseEvent* e) {
    if (m_editing) {
        if (Preferences::instance().autoSave() && m_autoSave.isActive()) { m_autoSave.stop(); autoSave(); }
        if (isDirty()) {
            const int answer = askOnClose ? askOnClose() : 1;
            if (answer == 2) { e->ignore(); return; }
            if (answer == 0 && !save()) { e->ignore(); return; }
        }
        Recovery::instance().drop("window-" + m_id);
        SheetStore::instance().releaseEdit(m_id, this);
        m_editing = false;
    }
    e->accept();
}
