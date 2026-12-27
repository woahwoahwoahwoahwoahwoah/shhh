#include "FocusKeeper.h"
#include "core/Input.h"
#include "core/Preferences.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QWindow>
#include <QtGui/private/qguiapplication_p.h>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#ifndef WM_POINTERACTIVATE
#define WM_POINTERACTIVATE 0x024B
#endif
#endif

namespace {
QList<FocusKeeper*> s_keepers;

#ifdef Q_OS_WIN
bool ours(HWND h) {
    DWORD pid = 0;
    if (h) GetWindowThreadProcessId(h, &pid);
    return pid == GetCurrentProcessId();
}
#endif

void keepAside(QWidget* w, bool aside) {
#ifdef Q_OS_WIN
    if (!w->windowHandle() || !w->windowHandle()->handle()) return;
    const HWND h = reinterpret_cast<HWND>(w->windowHandle()->winId());
    const LONG_PTR was = GetWindowLongPtrW(h, GWL_EXSTYLE);
    LONG_PTR now = aside ? was | WS_EX_NOACTIVATE : was & ~LONG_PTR(WS_EX_NOACTIVATE);
    if (w->windowType() == Qt::Window) now |= WS_EX_APPWINDOW;
    if (now != was) SetWindowLongPtrW(h, GWL_EXSTYLE, now);
#else
    Q_UNUSED(w);
    Q_UNUSED(aside);
#endif
}
}

FocusKeeper::FocusKeeper(QWidget* window) : QObject(window), m_window(window) {
    s_keepers << this;
    window->setAttribute(Qt::WA_AlwaysShowToolTips);
    m_give.setSingleShot(true);
    connect(&m_give, &QTimer::timeout, this, &FocusKeeper::giveBack);
    m_watch.setInterval(30);
    connect(&m_watch, &QTimer::timeout, this, &FocusKeeper::watchPopup);
    m_idle.setSingleShot(true);
    m_idle.setInterval(kIdleMs);
    connect(&m_idle, &QTimer::timeout, this, [this] { if (m_field) finish(); });
    qApp->installEventFilter(this);
    qApp->installNativeEventFilter(this);
}

FocusKeeper::~FocusKeeper() {
    s_keepers.removeAll(this);
    if (!qApp) return;
    qApp->removeEventFilter(this);
    qApp->removeNativeEventFilter(this);
}

FocusKeeper* FocusKeeper::of(const QWidget* w) {
    for (FocusKeeper* k : std::as_const(s_keepers)) if (k->owns(w)) return k;
    return nullptr;
}

void FocusKeeper::lend(QWidget* field) { if (FocusKeeper* k = of(field)) k->borrow(field); }

void FocusKeeper::returned(QWidget* field) {
    for (FocusKeeper* k : std::as_const(s_keepers)) if (k->m_field == field) k->finish();
}

bool FocusKeeper::stepAside() {
    for (FocusKeeper* k : std::as_const(s_keepers)) if (!k->m_field && k->inFront()) return k->giveBack();
    return false;
}

bool FocusKeeper::owns(const QWidget* w) const {
    for (const QWidget* top = w ? w->window() : nullptr; top; top = top->parentWidget() ? top->parentWidget()->window() : nullptr) {
        if (top == m_window) return true;
        if (top->windowType() != Qt::Popup && top->windowType() != Qt::ToolTip) return false;
    }
    return false;
}

QWidget* FocusKeeper::fieldAt(QWidget* w, bool* number) {
    *number = false;
    for (QWidget* p = w; p; p = p->isWindow() ? nullptr : p->parentWidget()) {
        if (auto* line = qobject_cast<QLineEdit*>(p)) {
            if (line->isReadOnly() || !line->isEnabled()) return nullptr;
            *number = qobject_cast<QAbstractSpinBox*>(line->parentWidget());
            return line;
        }
        if (auto* plain = qobject_cast<QPlainTextEdit*>(p)) return plain->isReadOnly() || !plain->isEnabled() ? nullptr : plain;
        if (auto* rich = qobject_cast<QTextEdit*>(p)) return rich->isReadOnly() || !rich->isEnabled() ? nullptr : rich;
    }
    return nullptr;
}

bool FocusKeeper::asks(const QWidget* dialog) const {
    if (m_pressed.isValid() && m_pressed.elapsed() < kAnswerMs) return true;
    for (const QWidget* top = dialog ? dialog->window() : nullptr; top; top = top->parentWidget() ? top->parentWidget()->window() : nullptr)
        if (top == m_window) return true;
    return false;
}

bool FocusKeeper::inFront() const {
#ifdef Q_OS_WIN
    return m_window->testAttribute(Qt::WA_WState_Created) && GetForegroundWindow() == reinterpret_cast<HWND>(m_window->winId());
#else
    return m_window->isActiveWindow();
#endif
}

void FocusKeeper::noteFront() {
#ifdef Q_OS_WIN
    const HWND front = GetForegroundWindow();
    if (front && !ours(front)) m_before = reinterpret_cast<quintptr>(front);
#endif
}

void FocusKeeper::setField(QWidget* field) {
    m_field = field;
    keepAside(m_window, !field);
}

void FocusKeeper::standIn(bool on) {
    QWindow*& front = QGuiApplicationPrivate::focus_window;
    QWindow* self = m_window->windowHandle();
    if (on) {
        m_standsIn = !front && self;
        if (m_standsIn) front = self;
    } else if (std::exchange(m_standsIn, false) && front == self) front = nullptr;
}

void FocusKeeper::borrow(QWidget* field) {
    noteFront();
    m_give.stop();
    setField(field);
    m_window->activateWindow();
    field->setFocus(Qt::MouseFocusReason);
}

void FocusKeeper::finish() {
    m_idle.stop();
    const QPointer<QWidget> field = m_field;
    setField(nullptr);
    if (field && field->hasFocus()) m_window->setFocus(Qt::OtherFocusReason);
    giveBackSoon();
}

bool FocusKeeper::giveBack() {
    if (m_field || QApplication::activePopupWidget() || QApplication::activeModalWidget() || !inFront()) return false;
    if (QApplication::mouseButtons() != Qt::NoButton) {
        giveBackSoon(40);
        return false;
    }
#ifdef Q_OS_WIN
    const HWND before = reinterpret_cast<HWND>(m_before);
    if (before && IsWindow(before) && IsWindowVisible(before) && !IsIconic(before) && !ours(before) && SetForegroundWindow(before)) return true;
#endif
    const Preferences& p = Preferences::instance();
    return Windows::handBack(quintptr(m_window->winId()), p.targetMode() == Preferences::TargetMode::SystemWide ? QString() : p.targetExe());
}

void FocusKeeper::watchPopup() {
    QWidget* open = QApplication::activePopupWidget();
    if (!open || !owns(open)) {
        m_watch.stop();
        return;
    }
#ifdef Q_OS_WIN
    const HWND front = GetForegroundWindow();
    if (ours(front)) return;
    bool pressed = false;
    for (int button : {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON}) pressed |= (GetAsyncKeyState(button) & 0x8001) != 0;
    POINT at{};
    GetCursorPos(&at);
    if (reinterpret_cast<quintptr>(front) == m_frontAtOpen && (!pressed || ours(WindowFromPoint(at)))) return;
    for (int i = 0; i < 8 && QApplication::activePopupWidget(); ++i) QApplication::activePopupWidget()->close();
#endif
}

bool FocusKeeper::nativeEventFilter(const QByteArray& type, void* message, qintptr* result) {
#ifdef Q_OS_WIN
    Q_UNUSED(type);
    const MSG* msg = static_cast<const MSG*>(message);
    if (msg->message != WM_MOUSEACTIVATE && msg->message != WM_POINTERACTIVATE) return false;
    if (!owns(QWidget::find(WId(msg->hwnd)))) return false;
    noteFront();
    *result = MA_NOACTIVATE;
    return true;
#else
    Q_UNUSED(type);
    Q_UNUSED(message);
    Q_UNUSED(result);
    return false;
#endif
}

bool FocusKeeper::eventFilter(QObject* o, QEvent* e) {
    if (!o->isWidgetType()) return false;
    auto* w = static_cast<QWidget*>(o);
    bool number = false;
    switch (e->type()) {
    case QEvent::MouseButtonPress:
        if (!owns(w)) break;
        m_pressed.start();
        if (QWidget* field = fieldAt(w, &number)) {
            if (field != m_field) borrow(field);
            if (number) m_idle.start();
            else m_idle.stop();
        }
        break;
    case QEvent::MouseButtonRelease:
        if (!owns(w)) break;
        m_pressed.start();
        if (!m_field) giveBackSoon();
        else if (fieldAt(w, &number) != m_field) finish();
        break;
    case QEvent::KeyPress:
        if (w == m_field) {
            if (m_idle.isActive()) m_idle.start();
            const int key = static_cast<QKeyEvent*>(e)->key();
            const bool enter = (key == Qt::Key_Return || key == Qt::Key_Enter) && qobject_cast<QLineEdit*>(w);
            if (enter || key == Qt::Key_Escape)
                QTimer::singleShot(0, this, [this, was = m_field] { if (was && m_field == was && was->isVisible()) finish(); });
        }
        break;
    case QEvent::FocusOut:
        if (w == m_field && static_cast<QFocusEvent*>(e)->reason() != Qt::PopupFocusReason)
            QTimer::singleShot(0, this, [this, was = m_field] {
                if (!was || m_field != was || was->hasFocus()) return;
                QWidget* now = QApplication::focusWidget();
                bool counts = false;
                QWidget* next = now && owns(now) ? fieldAt(now, &counts) : nullptr;
                setField(next);
                if (next && counts) m_idle.start();
                else m_idle.stop();
                if (!next) giveBackSoon();
            });
        break;
    case QEvent::WinIdChange:
        if (w == m_window) keepAside(w, !m_field);
        break;
    case QEvent::Show:
        if (w == m_window) keepAside(w, !m_field);
        else if (w->windowType() == Qt::Popup && w->isWindow() && owns(w)) {
            keepAside(w, true);
            standIn(true);
#ifdef Q_OS_WIN
            m_frontAtOpen = reinterpret_cast<quintptr>(GetForegroundWindow());
            for (int button : {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON}) GetAsyncKeyState(button);
#endif
            m_watch.start();
        }
        break;
    case QEvent::ShowToParent:
        if (m_standsIn && w->isWindow() && owns(w)) standIn(false);
        break;
    case QEvent::Hide:
        if (w->windowType() == Qt::Popup && w->isWindow() && w != m_window && owns(w)) giveBackSoon(20);
        break;
    case QEvent::WindowBlocked:
        if (w != m_window || !w->isVisible() || !asks(QApplication::activeModalWidget())) break;
        noteFront();
        m_give.stop();
        keepAside(w, false);
        w->activateWindow();
        break;
    case QEvent::WindowUnblocked:
        if (w != m_window) break;
        keepAside(w, !m_field);
        giveBackSoon(60);
        break;
    case QEvent::WindowActivate:
        if (w == m_window && !m_field) m_before = 0;
        break;
    default:
        break;
    }
    return false;
}
