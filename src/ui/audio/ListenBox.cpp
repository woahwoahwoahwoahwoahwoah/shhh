#include "ListenBox.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"
#include "ui/transcribe/TranscribeWidgets.h"
#include "ui/viewer/Floaters.h"
#include "ui/viewer/ListeningFloater.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>
#include <iterator>

using TranscribeUi::label;

namespace {
constexpr Button::Variant kLooks[] = {Button::Secondary, Button::Secondary, Button::Primary, Button::Primary, Button::Secondary, Button::Ghost};
}

ListenBox::ListenBox(QWidget* parent) : Card(QMargins(24, 28, 24, 24), false, 8, parent) {
    setObjectName("audioListen");
    auto* v = body();
    m_icon = new IconTile("listen", 52, 26);
    v->addWidget(m_icon, 0, Qt::AlignHCenter);
    v->addSpacing(4);
    m_title = new ElidedLabel;
    m_title->setObjectName("audioListenTitle");
    m_title->setElideMode(Qt::ElideRight);
    m_title->setFont(uiFont(17, QFont::DemiBold));
    m_title->setAlignment(Qt::AlignCenter);
    m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    v->addWidget(m_title);
    m_text = label({}, 12, QFont::Normal, "2", true);
    m_text->setObjectName("audioListenText");
    m_text->setAlignment(Qt::AlignCenter);
    v->addWidget(m_text);
    v->addSpacing(6);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    row->addStretch(1);
    for (int i = 0; i < int(std::size(kLooks)); ++i) {
        auto* b = new Button({}, {}, kLooks[i]);
        b->setObjectName(QStringLiteral("audioListenStep%1").arg(i));
        connect(b, &QAbstractButton::clicked, this, [this, i] {
            ListeningPanel* p = m_panel ? m_panel.data() : ListeningPanel::present();
            if (p && i < p->steps().size()) p->steps()[i].button->click();
        });
        row->addWidget(b);
        m_buttons << b;
    }
    row->addStretch(1);
    v->addLayout(row);
    m_floater = new Button({}, "window", Button::Ghost, true);
    m_floater->setObjectName("audioListenFloater");
    connect(m_floater, &QAbstractButton::clicked, this, [] { ListeningPanel::present(); });
    v->addWidget(m_floater, 0, Qt::AlignHCenter);
    v->addStretch(1);
    connect(&FloaterManager::instance(), &FloaterManager::changed, this, &ListenBox::follow);
    follow();
    refresh();
}

ListenBox::~ListenBox() = default;

void ListenBox::follow() {
    ListeningPanel* p = ListeningPanel::current();
    if (p != m_panel) {
        if (m_panel) m_panel->disconnect(this);
        m_panel = p;
        if (p) {
            connect(p, &ListeningPanel::refreshed, this, [this] { follow(); refresh(); });
            connect(p, &ListeningPanel::said, this, &ListenBox::say);
        }
    }
    refresh();
}

void ListenBox::refresh() {
    if (!m_panel) {
        for (Button* b : std::as_const(m_buttons)) b->hide();
        Button* start = m_buttons.first();
        start->setText(QStringLiteral("Start listening"));
        start->setIconName("listen");
        start->setEnabled(true);
        start->setToolTip(QStringLiteral("Opens the Listening floater and starts it"));
        start->show();
    } else {
        for (int i = 0; i < m_buttons.size(); ++i) {
            const auto step = m_panel->steps().value(i);
            Button* b = m_buttons[i];
            if (!step.button) { b->hide(); continue; }
            b->setText(step.text.isEmpty() ? step.button->text() : step.text);
            b->setIconName(step.icon);
            b->setEnabled(step.button->isEnabled());
            b->setToolTip(step.button->toolTip());
            b->setVisible(!step.button->isHidden());
        }
    }
    m_floater->setText(m_panel ? QStringLiteral("Show the floater") : QStringLiteral("Open the floater"));
    m_floater->setToolTip(m_panel ? QStringLiteral("Brings the Listening floater to the front, with the notes it has written")
                                  : QStringLiteral("The Listening floater stays on top of your other windows"));
    say();
}

void ListenBox::say() {
    const bool idle = !m_panel || m_panel->idle();
    m_icon->setEmphasis(m_panel && m_panel->listener()->listening() ? 1 : 0);
    m_title->setFullText(idle ? QStringLiteral("Listen to this PC") : m_panel->status());
    if (idle) {
        m_text->setText(QStringLiteral("For piano music that plays right now, in a video, a player or a game. The Listening floater writes the notes "
                                       "down while you hear them, and saves them as a sheet."));
        return;
    }
    m_text->setText(m_panel->problem().isEmpty() ? m_panel->count() : m_panel->problem());
}
