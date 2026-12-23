#include "MidiPanel.h"
#include "core/Bus.h"
#include "core/MidiDevices.h"
#include "core/Notation.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"

#include <QDesktopServices>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace {
Tag::Tone toneOf(MidiDevices::Status s) {
    switch (s) {
    case MidiDevices::Status::Connected: return Tag::Success;
    case MidiDevices::Status::Waiting: return Tag::Warning;
    case MidiDevices::Status::Failed: return Tag::Danger;
    case MidiDevices::Status::Off: break;
    }
    return Tag::Neutral;
}

QStringList choices(const QStringList& there, const QString& chosen, QStringList* names) {
    *names = there;
    QStringList shown = there;
    if (!chosen.isEmpty() && !there.contains(chosen)) {
        names->append(chosen);
        shown.append(chosen + QStringLiteral(" (not connected)"));
    }
    return shown;
}
}

MidiPanel::MidiPanel(const QString& prefix, QWidget* parent) : QWidget(parent), m_prefix(prefix) {
    setObjectName(prefix + QStringLiteral("Midi"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    MidiDevices& midi = MidiDevices::instance();

    auto row = [&](const QString& what, const QString& icon, Dropdown*& list, Button*& connectButton, Tag*& state, QLabel*& note,
                   const QString& tip, QWidget* extra) {
        auto* head = new QHBoxLayout;
        head->setSpacing(6);
        head->addWidget(new IconView(icon, 13, "2"), 0, Qt::AlignVCenter);
        head->addWidget(makeLabel(what, 12, QFont::Medium, "1"));
        head->addSpacing(2);
        state = new Tag(MidiDevices::statusText(MidiDevices::Status::Off), Tag::Neutral, true);
        head->addWidget(state);
        head->addStretch();
        head->addWidget(extra);
        v->addLayout(head);
        auto* line = new QHBoxLayout;
        line->setSpacing(6);
        list = new Dropdown({}, {}, "sound");
        list->setAccessibleName(what);
        list->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        list->setToolTip(tip);
        line->addWidget(list, 1);
        connectButton = new Button(QStringLiteral("Connect"), {}, Button::Secondary, true);
        line->addWidget(connectButton);
        v->addLayout(line);
        note = makeLabel({}, 12, QFont::Normal, "3", true);
        note->hide();
        v->addWidget(note);
    };
    auto* refresh = new IconButton("refresh", QStringLiteral("Look for MIDI devices again (shhh also looks every 2 seconds)"), 26, 14);
    refresh->setObjectName(prefix + QStringLiteral("MidiRefresh"));
    auto* virtualOuts = new IconButton("plus", QStringLiteral("Virtual outputs: a MIDI device of shhh's own that other apps can choose"), 26, 14);
    virtualOuts->setObjectName(prefix + QStringLiteral("MidiVirtual"));
    row(QStringLiteral("MIDI Input"), QStringLiteral("keyboard"), m_in, m_inConnect, m_inState, m_inNote,
        QStringLiteral("A MIDI keyboard: with Bridge MIDI to QWERTY on, its notes are pressed as QWERTY keys"), refresh);
    m_in->setObjectName(prefix + QStringLiteral("MidiInput"));
    m_inConnect->setObjectName(prefix + QStringLiteral("MidiInputConnect"));
    m_inState->setObjectName(prefix + QStringLiteral("MidiInputState"));
    m_inNote->setObjectName(prefix + QStringLiteral("MidiInputNote"));
    const QString lowest = Notation::midiName(MidiDevices::kBridgeLowest), highest = Notation::midiName(MidiDevices::kBridgeHighest);
    m_bridge = new CheckBox(QStringLiteral("Bridge MIDI to QWERTY"), midi.inputToKeys());
    m_bridge->setObjectName(prefix + QStringLiteral("MidiBridge"));
    m_bridge->setDetail(QStringLiteral("%1 to %2").arg(lowest, highest));
    m_bridge->setToolTip(QStringLiteral("Each note from %1 to %2 presses and releases its QWERTY key in your game, chords too, in any mode "
                                        "and without starting the Autoplayer. In Natural Mode shhh follows them as your playing. Notes "
                                        "outside the 61 QWERTY keys aren't pressed.").arg(lowest, highest));
    v->insertWidget(v->indexOf(m_inNote), m_bridge);
    m_bridgeNote = makeLabel({}, 12, QFont::Normal, "3", true);
    m_bridgeNote->setObjectName(prefix + QStringLiteral("MidiBridgeNote"));
    m_bridgeNote->hide();
    v->insertWidget(v->indexOf(m_inNote) + 1, m_bridgeNote);
    m_bridgeHide.setSingleShot(true);
    m_bridgeHide.setInterval(5000);
    connect(&m_bridgeHide, &QTimer::timeout, m_bridgeNote, &QWidget::hide);
    connect(m_bridge, &QAbstractButton::clicked, this, [this](bool on) {
        MidiDevices::instance().setInputToKeys(on);
        toast(on ? QStringLiteral("Bridge MIDI to QWERTY: your MIDI keyboard presses QWERTY keys") : QStringLiteral("Bridge MIDI to QWERTY off"),
              "keyboard");
    });
    connect(&midi, &MidiDevices::outsideBridge, this, [this, lowest, highest](int note) {
        m_bridgeNote->setText(QStringLiteral("%1 isn't pressed: QWERTY keys go from %2 to %3").arg(Notation::midiName(note), lowest, highest));
        m_bridgeNote->show();
        m_bridgeHide.start();
    });
    v->addSpacing(6);
    v->addWidget(new Divider);
    v->addSpacing(6);
    row(QStringLiteral("MIDI Output"), QStringLiteral("sound"), m_out, m_outConnect, m_outState, m_outNote,
        QStringLiteral("Where the notes shhh plays also go, as MIDI: a synthesizer, a game that reads MIDI, or a virtual output of yours"),
        virtualOuts);
    m_out->setObjectName(prefix + QStringLiteral("MidiOutput"));
    m_outConnect->setObjectName(prefix + QStringLiteral("MidiOutputConnect"));
    m_outState->setObjectName(prefix + QStringLiteral("MidiOutputState"));
    m_outNote->setObjectName(prefix + QStringLiteral("MidiOutputNote"));

    connect(virtualOuts, &QAbstractButton::clicked, this, [this] { VirtualMidiDialog::open(this); });
    connect(refresh, &QAbstractButton::clicked, this, [] {
        MidiDevices& m = MidiDevices::instance();
        m.refresh();
        toast(QStringLiteral("%1 MIDI input%2 · %3 MIDI output%4")
                  .arg(m.inputs().size()).arg(m.inputs().size() == 1 ? "" : "s")
                  .arg(m.outputs().size()).arg(m.outputs().size() == 1 ? "" : "s"), "refresh");
    });

    connect(m_inConnect, &QAbstractButton::clicked, this, [this] {
        MidiDevices& m = MidiDevices::instance();
        if (m.inputStatus() != MidiDevices::Status::Off) {
            m.disconnectInput();
            toast(QStringLiteral("MIDI input disconnected"), "sound");
            return;
        }
        const int i = m_in->currentIndex();
        if (i < 0 || i >= m_inNames.size()) return;
        m.connectInput(m_inNames[i]);
        if (m.inputStatus() == MidiDevices::Status::Connected)
            toast(m.inputToKeys() ? QStringLiteral("MIDI input: %1. Its notes press QWERTY keys").arg(m.inputName())
                                  : QStringLiteral("MIDI input: %1").arg(m.inputName()), "sound");
    });
    connect(m_outConnect, &QAbstractButton::clicked, this, [this] {
        MidiDevices& m = MidiDevices::instance();
        if (m.outputStatus() != MidiDevices::Status::Off) {
            m.disconnectOutput();
            toast(QStringLiteral("MIDI output disconnected"), "sound");
            return;
        }
        const int i = m_out->currentIndex();
        if (i < 0 || i >= m_outNames.size()) return;
        m.connectOutput(m_outNames[i]);
        if (m.outputStatus() == MidiDevices::Status::Connected) toast(QStringLiteral("MIDI output: %1").arg(m.outputName()), "sound");
    });
    connect(m_in, &Dropdown::changed, this, [this] {
        MidiDevices& m = MidiDevices::instance();
        const int i = m_in->currentIndex();
        if (i >= 0 && i < m_inNames.size() && m.inputStatus() != MidiDevices::Status::Off && m_inNames[i] != m.inputName()) m.connectInput(m_inNames[i]);
    });
    connect(m_out, &Dropdown::changed, this, [this] {
        MidiDevices& m = MidiDevices::instance();
        const int i = m_out->currentIndex();
        if (i >= 0 && i < m_outNames.size() && m.outputStatus() != MidiDevices::Status::Off && m_outNames[i] != m.outputName()) m.connectOutput(m_outNames[i]);
    });
    connect(m_in, &Dropdown::aboutToOpen, this, [] { MidiDevices::instance().refresh(); });
    connect(m_out, &Dropdown::aboutToOpen, this, [] { MidiDevices::instance().refresh(); });
    connect(&midi, &MidiDevices::changed, this, &MidiPanel::sync);
    connect(&midi, &MidiDevices::inputNote, this, [this](int, bool down) { if (down) flash(m_inState); });
    connect(&midi, &MidiDevices::outputNote, this, [this] { flash(m_outState); });
    sync();
}

void MidiPanel::flash(Tag* tag) {
    if (tag->property("flashing").toBool()) return;
    tag->setProperty("flashing", true);
    tag->setTone(Tag::Accent);
    QPointer<Tag> t = tag;
    QTimer::singleShot(140, this, [this, t] {
        if (!t) return;
        t->setProperty("flashing", false);
        sync();
    });
}

void MidiPanel::sync() {
    MidiDevices& m = MidiDevices::instance();
    if (m_bridge->isChecked() != m.inputToKeys()) m_bridge->setCheckedSilently(m.inputToKeys());
    auto show = [](Dropdown* list, QStringList* names, const QStringList& there, const QString& chosen, const QString& none) {
        const QStringList shown = choices(there, chosen, names);
        const qsizetype at = names->indexOf(chosen);
        list->setOptions(shown, at >= 0 ? shown[at] : shown.value(0));
        list->setPlaceholder(none);
        list->setEnabled(!shown.isEmpty());
    };
    show(m_in, &m_inNames, m.inputs(), m.inputName(), QStringLiteral("No MIDI input found"));
    show(m_out, &m_outNames, m.outputs(), m.outputName(), QStringLiteral("No MIDI output found"));
    auto state = [](Tag* tag, Button* button, QLabel* note, MidiDevices::Status s, const QString& error, bool any) {
        if (!tag->property("flashing").toBool()) tag->setTone(toneOf(s));
        tag->setText(MidiDevices::statusText(s));
        button->setText(s == MidiDevices::Status::Off ? QStringLiteral("Connect") : QStringLiteral("Disconnect"));
        button->setEnabled(s != MidiDevices::Status::Off || any);
        note->setText(error);
        note->setVisible(!error.isEmpty());
    };
    state(m_inState, m_inConnect, m_inNote, m.inputStatus(), m.inputError(), !m_inNames.isEmpty());
    state(m_outState, m_outConnect, m_outNote, m.outputStatus(), m.outputError(), !m_outNames.isEmpty());
    m_bridge->setCheckedSilently(m.inputToKeys());
}

void VirtualMidiDialog::open(QWidget* parent) {
    VirtualMidiDialog d(parent ? parent->window() : nullptr);
    d.exec();
}

VirtualMidiDialog::VirtualMidiDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("Virtual MIDI outputs"));
    setObjectName(QStringLiteral("virtualMidi"));
    applyNativeTitleBar(this);
    setMinimumWidth(460);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(10);
    v->addWidget(makeLabel(QStringLiteral("Virtual MIDI outputs"), 18, QFont::DemiBold, "1", false, true));
    v->addWidget(makeLabel(QStringLiteral("A MIDI device of shhh's own, under a name you give it. Other apps (a piano game, a synthesizer) "
                                          "see it as a MIDI input and can choose it; choose it as the MIDI output here, and everything shhh "
                                          "plays goes to them: all 88 keys, chords, velocity, sustain. Your virtual outputs are made again "
                                          "each time shhh starts."),
                           12, QFont::Normal, "3", true));
    m_driver = makeLabel({}, 12, QFont::Medium, "2", true);
    m_driver->setObjectName(QStringLiteral("virtualMidiDriver"));
    m_driver->setTextFormat(Qt::PlainText);
    v->addWidget(m_driver);
    m_get = new Button(QStringLiteral("Get loopMIDI (free)…"), "arrow-up-right", Button::Ghost, true);
    m_get->setObjectName(QStringLiteral("virtualMidiGetDriver"));
    m_get->setToolTip(QStringLiteral("Opens loopMIDI's page (Tobias Erichsen) in your browser. You install it yourself: shhh never installs a driver."));
    connect(m_get, &QAbstractButton::clicked, this, [] { QDesktopServices::openUrl(QUrl(MidiDevices::driverUrl())); });
    v->addWidget(m_get, 0, Qt::AlignLeft);
    v->addWidget(new Divider);
    auto* host = new QWidget;
    m_list = new QVBoxLayout(host);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(6);
    v->addWidget(host);
    auto* line = new QHBoxLayout;
    line->setSpacing(6);
    m_name = new QLineEdit;
    m_name->setObjectName(QStringLiteral("virtualMidiName"));
    m_name->setPlaceholderText(QStringLiteral("Name, e.g. shhh Piano"));
    m_name->setAccessibleName(QStringLiteral("Port name"));
    m_name->setMaxLength(31);
    line->addWidget(m_name, 1);
    m_create = new Button(QStringLiteral("Create"), "plus", Button::Primary, true);
    m_create->setObjectName(QStringLiteral("virtualMidiCreate"));
    line->addWidget(m_create);
    v->addLayout(line);
    m_error = makeLabel({}, 12, QFont::Normal, "3", true);
    m_error->setObjectName(QStringLiteral("virtualMidiError"));
    m_error->hide();
    v->addWidget(m_error);
    auto create = [this] {
        QString error;
        const QString name = m_name->text().simplified();
        if (MidiDevices::instance().createVirtual(name, &error)) {
            m_name->clear();
            m_error->hide();
            toast(QStringLiteral("Virtual output “%1” created. Other apps can choose it now").arg(name), "sound");
        } else {
            m_error->setText(error);
            m_error->show();
        }
    };
    connect(m_create, &QAbstractButton::clicked, this, create);
    connect(m_name, &QLineEdit::returnPressed, this, create);
    auto* foot = new QHBoxLayout;
    foot->addStretch();
    auto* close = new Button(QStringLiteral("Close"), {}, Button::Secondary);
    close->setObjectName(QStringLiteral("virtualMidiClose"));
    connect(close, &QAbstractButton::clicked, this, &QDialog::accept);
    foot->addWidget(close);
    v->addLayout(foot);
    connect(&MidiDevices::instance(), &MidiDevices::changed, this, &VirtualMidiDialog::rebuild);
    MidiDevices::instance().refresh();
    rebuild();
}

void VirtualMidiDialog::rebuild() {
    MidiDevices& m = MidiDevices::instance();
    const QString driver = m.driver();
    if (driver.isEmpty())
        m_driver->setText(QStringLiteral("Needs a virtual MIDI driver, which isn't installed. Windows can't make a MIDI device by itself: "
                                         "install loopMIDI (free, by Tobias Erichsen), which comes with the driver, then come back here. "
                                         "shhh never installs a driver."));
    else
        m_driver->setText(QStringLiteral("Virtual MIDI driver: installed (%1).").arg(driver));
    m_get->setVisible(driver.isEmpty());
    m_name->setEnabled(!driver.isEmpty());
    m_create->setEnabled(!driver.isEmpty());
    while (QLayoutItem* item = m_list->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }
    const QStringList all = m.virtualOutputs();
    if (all.isEmpty()) {
        auto* none = makeLabel(QStringLiteral("No virtual outputs yet."), 12, QFont::Normal, "3");
        none->setObjectName(QStringLiteral("virtualMidiNone"));
        m_list->addWidget(none);
    }
    for (const QString& name : all) {
        auto* row = new QWidget;
        row->setObjectName(QStringLiteral("virtualMidiRow"));
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(8);
        auto* label = makeLabel(name, 13, QFont::Medium, "1");
        h->addWidget(label);
        const bool open = m.virtualOpen(name);
        const bool inUse = m.outputName() == name + MidiDevices::virtualSuffix() && m.outputConnected();
        auto* tag = new Tag(inUse ? QStringLiteral("In use") : open ? QStringLiteral("Open") : QStringLiteral("Not open"),
                            inUse ? Tag::Accent : open ? Tag::Success : Tag::Danger, true);
        h->addWidget(tag);
        if (!open && !m.virtualError(name).isEmpty()) tag->setToolTip(m.virtualError(name));
        h->addStretch();
        if (open && !inUse) {
            auto* use = new Button(QStringLiteral("Use as output"), {}, Button::Ghost, true);
            use->setObjectName(QStringLiteral("virtualMidiUse"));
            connect(use, &QAbstractButton::clicked, this, [name] {
                MidiDevices::instance().connectOutput(name + MidiDevices::virtualSuffix());
                toast(QStringLiteral("MIDI output: %1").arg(name), "sound");
            });
            h->addWidget(use);
        }
        auto* remove = new Button(QStringLiteral("Remove"), "trash", Button::Ghost, true);
        remove->setObjectName(QStringLiteral("virtualMidiRemove"));
        remove->setToolTip(QStringLiteral("Other apps no longer see it (its notes stop first)"));
        connect(remove, &QAbstractButton::clicked, this, [name] {
            MidiDevices::instance().removeVirtual(name);
            toast(QStringLiteral("Virtual output “%1” removed").arg(name), "trash");
        });
        h->addWidget(remove);
        m_list->addWidget(row);
    }
}
