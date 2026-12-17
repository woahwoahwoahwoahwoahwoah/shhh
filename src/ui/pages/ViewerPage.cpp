#include "Pages.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/SheetDocument.h"
#include "core/SheetStore.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include <QVBoxLayout>
#include "ui/viewer/NoteWorkspace.h"
#include "ui/viewer/RollView.h"

ViewerPage::ViewerPage()
    : Page("viewer", "Visual Viewer", "Every note of the loaded sheet on a time line. Click a note to play from it; turn on Edit to change notes.", 1400) {
    auto* floatBtn = new Button("Floating viewer", "window", Button::Secondary);
    floatBtn->setToolTip("A small always-on-top viewer that stays visible over your game");
    connect(floatBtn, &QAbstractButton::clicked, [] { emit Bus::instance().openFloatingViewer(); });
    header()->add(floatBtn);
    m_workspace = new NoteWorkspace(&SheetDocument::live(), false);
    body()->addWidget(m_workspace);
    finish();
    // The note view remembers its zoom per sheet.
    connect(&SheetDocument::live(), &SheetDocument::reloaded, this, [this] {
        const double z = SheetStateStore::instance().get(Autoplayer::instance().sheetId()).viewerZoom;
        m_workspace->roll()->setZoom(120.0 * z);
    });
    connect(m_workspace->roll(), &RollView::zoomChanged, this, [](double z) {
        auto& a = Autoplayer::instance();
        if (a.sheetId().isEmpty() || a.hasDraft()) return;
        SheetState s = SheetStateStore::instance().get(a.sheetId());
        s.viewerZoom = z / 120.0;
        SheetStateStore::instance().set(a.sheetId(), s);
    });
}

void ViewerPage::activated() {
    m_workspace->refresh();
    m_workspace->roll()->setFocus();
}
