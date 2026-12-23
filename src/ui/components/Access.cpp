#include "Access.h"
#include "Controls.h"

#include <QAccessible>
#include <QAccessibleWidget>
#include <QAction>
#include <QHash>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>

namespace {
int countOf(const QWidget* w) {
    if (const auto* s = qobject_cast<const SegmentedControl*>(w)) return int(s->options().size());
    if (const auto* t = qobject_cast<const TabBar*>(w)) return t->count();
    return 0;
}

int indexOf(const QWidget* w) {
    if (const auto* s = qobject_cast<const SegmentedControl*>(w)) return s->index();
    if (const auto* t = qobject_cast<const TabBar*>(w)) return t->index();
    return -1;
}

QString nameOf(const QWidget* w, int i) {
    if (const auto* s = qobject_cast<const SegmentedControl*>(w)) return s->options().value(i);
    if (const auto* t = qobject_cast<const TabBar*>(w)) return t->tabText(i);
    return {};
}

QString tipOf(const QWidget* w, int i) {
    if (const auto* s = qobject_cast<const SegmentedControl*>(w)) return s->optionTip(i);
    if (const auto* t = qobject_cast<const TabBar*>(w)) return t->tip(i);
    return {};
}

QRect rectOf(const QWidget* w, int i) {
    if (const auto* s = qobject_cast<const SegmentedControl*>(w)) return s->optionRect(i);
    if (const auto* t = qobject_cast<const TabBar*>(w)) return t->tabRect(i);
    return {};
}

void choose(QWidget* w, int i) {
    if (!w->isEnabled()) return;
    if (auto* s = qobject_cast<SegmentedControl*>(w)) s->setIndex(i);
    else if (auto* t = qobject_cast<TabBar*>(w)) t->setIndex(i);
}

class OptionAccess : public QAccessibleInterface, public QAccessibleActionInterface {
public:
    OptionAccess(QWidget* owner, int index) : m_owner(owner), m_index(index) {}
    bool isValid() const override { return m_owner && m_index < countOf(m_owner); }
    QObject* object() const override { return nullptr; }
    QWindow* window() const override {
        QAccessibleInterface* up = parent();
        return up ? up->window() : nullptr;
    }
    QAccessibleInterface* parent() const override { return m_owner ? QAccessible::queryAccessibleInterface(m_owner) : nullptr; }
    QAccessibleInterface* child(int) const override { return nullptr; }
    QAccessibleInterface* childAt(int, int) const override { return nullptr; }
    int childCount() const override { return 0; }
    int indexOfChild(const QAccessibleInterface*) const override { return -1; }
    QAccessible::Role role() const override { return qobject_cast<TabBar*>(m_owner) ? QAccessible::PageTab : QAccessible::RadioButton; }
    QRect rect() const override {
        if (!isValid()) return {};
        const QRect r = rectOf(m_owner, m_index);
        return {m_owner->mapToGlobal(r.topLeft()), r.size()};
    }
    QAccessible::State state() const override {
        QAccessible::State s;
        if (!isValid()) {
            s.invalid = true;
            return s;
        }
        const bool chosen = indexOf(m_owner) == m_index;
        s.selectable = s.focusable = true;
        s.selected = chosen;
        s.focused = chosen && m_owner->hasFocus();
        s.disabled = !m_owner->isEnabled();
        s.invisible = !m_owner->isVisible();
        if (role() == QAccessible::RadioButton) {
            s.checkable = true;
            s.checked = chosen;
        }
        return s;
    }
    QString text(QAccessible::Text t) const override {
        if (!isValid()) return {};
        return t == QAccessible::Name ? nameOf(m_owner, m_index) : t == QAccessible::Description ? tipOf(m_owner, m_index) : QString();
    }
    void setText(QAccessible::Text, const QString&) override {}
    void* interface_cast(QAccessible::InterfaceType t) override {
        return t == QAccessible::ActionInterface ? static_cast<QAccessibleActionInterface*>(this) : nullptr;
    }
    QStringList actionNames() const override { return {pressAction()}; }
    void doAction(const QString& name) override {
        if (isValid() && name == pressAction()) choose(m_owner, m_index);
    }
    QStringList keyBindingsForAction(const QString&) const override { return {}; }

private:
    QPointer<QWidget> m_owner;
    int m_index;
};

class ChoiceAccess : public QAccessibleWidget, public QAccessibleSelectionInterface {
public:
    ChoiceAccess(QWidget* w, QAccessible::Role role) : QAccessibleWidget(w, role) {}
    ~ChoiceAccess() override {
        for (QAccessible::Id id : std::as_const(m_options)) QAccessible::deleteAccessibleInterface(id);
    }
    int childCount() const override { return countOf(widget()); }
    QAccessibleInterface* child(int i) const override {
        if (i < 0 || i >= childCount()) return nullptr;
        if (const QAccessible::Id id = m_options.value(i)) return QAccessible::accessibleInterface(id);
        auto* option = new OptionAccess(widget(), i);
        m_options.insert(i, QAccessible::registerAccessibleInterface(option));
        return option;
    }
    int indexOfChild(const QAccessibleInterface* one) const override {
        for (auto it = m_options.cbegin(); it != m_options.cend(); ++it)
            if (QAccessible::accessibleInterface(it.value()) == one) return it.key();
        return -1;
    }
    QAccessibleInterface* focusChild() const override { return widget()->hasFocus() ? child(indexOf(widget())) : nullptr; }
    QString text(QAccessible::Text t) const override {
        return t == QAccessible::Value ? nameOf(widget(), indexOf(widget())) : QAccessibleWidget::text(t);
    }
    void* interface_cast(QAccessible::InterfaceType t) override {
        return t == QAccessible::SelectionInterface ? static_cast<QAccessibleSelectionInterface*>(this) : QAccessibleWidget::interface_cast(t);
    }
    int selectedItemCount() const override { return childCount() ? 1 : 0; }
    QList<QAccessibleInterface*> selectedItems() const override {
        QAccessibleInterface* one = child(indexOf(widget()));
        return one ? QList<QAccessibleInterface*>{one} : QList<QAccessibleInterface*>{};
    }
    bool select(QAccessibleInterface* one) override {
        const int i = indexOfChild(one);
        if (i < 0 || !widget()->isEnabled()) return false;
        choose(widget(), i);
        return true;
    }
    bool unselect(QAccessibleInterface*) override { return false; }
    bool selectAll() override { return false; }
    bool clear() override { return false; }

private:
    mutable QHash<int, QAccessible::Id> m_options;
};

class SliderAccess : public QAccessibleWidget, public QAccessibleValueInterface {
public:
    explicit SliderAccess(Slider* s) : QAccessibleWidget(s, QAccessible::Slider) {}
    QVariant currentValue() const override { return slider()->value(); }
    void setCurrentValue(const QVariant& v) override { if (slider()->isEnabled()) slider()->pick(v.toInt()); }
    QVariant minimumValue() const override { return slider()->minimum(); }
    QVariant maximumValue() const override { return slider()->maximum(); }
    QVariant minimumStepSize() const override { return slider()->snap(); }
    QString text(QAccessible::Text t) const override {
        return t == QAccessible::Value ? QString::number(slider()->value()) : QAccessibleWidget::text(t);
    }
    void* interface_cast(QAccessible::InterfaceType t) override {
        return t == QAccessible::ValueInterface ? static_cast<QAccessibleValueInterface*>(this) : QAccessibleWidget::interface_cast(t);
    }
    QStringList actionNames() const override { return QStringList{increaseAction(), decreaseAction()} + QAccessibleWidget::actionNames(); }
    void doAction(const QString& name) override {
        const int by = name == increaseAction() ? slider()->snap() : name == decreaseAction() ? -slider()->snap() : 0;
        if (by) setCurrentValue(slider()->value() + by);
        else QAccessibleWidget::doAction(name);
    }

private:
    Slider* slider() const { return static_cast<Slider*>(object()); }
};

class PressAccess : public QAccessibleWidget {
public:
    PressAccess(QAbstractButton* b, QAccessible::Role role) : QAccessibleWidget(b, role) {}
    QStringList actionNames() const override { return QStringList{pressAction()} + QAccessibleWidget::actionNames(); }
    void doAction(const QString& name) override {
        if (name == pressAction() || name == showMenuAction()) QMetaObject::invokeMethod(object(), "click", Qt::QueuedConnection);
        else QAccessibleWidget::doAction(name);
    }
};

class DropdownAccess : public PressAccess {
public:
    explicit DropdownAccess(Dropdown* d) : PressAccess(d, QAccessible::ComboBox) {}
    QString text(QAccessible::Text t) const override { return t == QAccessible::Value ? list()->current() : PressAccess::text(t); }
    void setText(QAccessible::Text t, const QString& text) override {
        if (t == QAccessible::Value && list()->isEnabled()) list()->setCurrent(text);
        else if (t != QAccessible::Value) PressAccess::setText(t, text);
    }
    QAccessible::State state() const override {
        QAccessible::State s = PressAccess::state();
        s.hasPopup = s.expandable = true;
        s.expanded = list()->isOpen();
        s.collapsed = !s.expanded;
        return s;
    }
    QStringList actionNames() const override { return QStringList{showMenuAction()} + PressAccess::actionNames(); }

private:
    Dropdown* list() const { return static_cast<Dropdown*>(object()); }
};

class RecorderAccess : public PressAccess {
public:
    explicit RecorderAccess(KeyRecorder* r) : PressAccess(r, QAccessible::Button) {}
    QString text(QAccessible::Text t) const override {
        if (t != QAccessible::Name) return PressAccess::text(t);
        const auto* r = static_cast<KeyRecorder*>(object());
        const QString key = r->recording() ? QStringLiteral("press a key") : r->keyName().isEmpty() ? QStringLiteral("no key") : r->keyName();
        return r->accessibleName().isEmpty() ? key : QStringLiteral("%1: %2").arg(r->accessibleName(), key);
    }
};

class FieldButtonAccess : public PressAccess {
public:
    explicit FieldButtonAccess(QToolButton* b) : PressAccess(b, QAccessible::Button) {}
    QAccessible::Role role() const override { return clears() ? QAccessible::Button : QAccessible::Graphic; }
    QString text(QAccessible::Text t) const override {
        const QString said = PressAccess::text(t);
        return t != QAccessible::Name || !said.isEmpty() ? said : clears() ? QStringLiteral("Clear") : QStringLiteral("Search");
    }

private:
    bool clears() const {
        const QAction* a = static_cast<QToolButton*>(object())->defaultAction();
        return a && a->objectName() == QLatin1String("_q_qlineeditclearaction");
    }
};

QAccessibleInterface* describe(const QString& kind, QObject* o) {
    if (kind == QLatin1String("SegmentedControl")) return new ChoiceAccess(static_cast<QWidget*>(o), QAccessible::Grouping);
    if (kind == QLatin1String("TabBar")) return new ChoiceAccess(static_cast<QWidget*>(o), QAccessible::PageTabList);
    if (kind == QLatin1String("Slider")) return new SliderAccess(static_cast<Slider*>(o));
    if (kind == QLatin1String("Dropdown")) return new DropdownAccess(static_cast<Dropdown*>(o));
    if (kind == QLatin1String("KeyRecorder")) return new RecorderAccess(static_cast<KeyRecorder*>(o));
    if (kind == QLatin1String("QLineEditIconButton")) return new FieldButtonAccess(static_cast<QToolButton*>(o));
    return nullptr;
}
}

void teachScreenReaders() {
    static const bool once = [] {
        QAccessible::installFactory(describe);
        return true;
    }();
    Q_UNUSED(once);
}

void tellChoice(QWidget* w, int index) {
    if (!QAccessible::isActive()) return;
    QAccessibleEvent chosen(w, QAccessible::Selection);
    chosen.setChild(index);
    QAccessible::updateAccessibility(&chosen);
    QTimer::singleShot(0, w, [w] {
        if (!w->hasFocus()) return;
        QAccessibleEvent focus(w, QAccessible::Focus);
        focus.setChild(indexOf(w));
        QAccessible::updateAccessibility(&focus);
    });
}

void tellValue(QWidget* w, const QVariant& value) {
    if (!QAccessible::isActive()) return;
    QAccessibleValueChangeEvent e(w, value);
    QAccessible::updateAccessibility(&e);
}

void tellName(QWidget* w) {
    if (!QAccessible::isActive()) return;
    QAccessibleEvent e(w, QAccessible::NameChanged);
    QAccessible::updateAccessibility(&e);
}

void nameControl(QWidget* control, const QString& name) {
    if (!control || name.isEmpty()) return;
    const auto give = [&name](QWidget* w) { if (w->accessibleName().isEmpty()) w->setAccessibleName(name); };
    if (auto* number = qobject_cast<NumberField*>(control)) {
        give(control);
        give(number->spin());
    } else if (auto* value = qobject_cast<ValueControl*>(control)) {
        give(control);
        give(value->slider());
        nameControl(value->field(), name);
    } else if (auto* slider = qobject_cast<SliderField*>(control)) {
        give(control);
        give(slider->slider());
        give(slider->spin());
    } else if (auto* range = qobject_cast<RangeControl*>(control)) {
        give(control);
        give(range->slider());
        give(range->field());
    } else if (auto* button = qobject_cast<QAbstractButton*>(control)) {
        if (button->text().isEmpty()) give(button);
    } else if (qobject_cast<SegmentedControl*>(control) || qobject_cast<Slider*>(control) || qobject_cast<TabBar*>(control)
               || qobject_cast<QAbstractSpinBox*>(control) || qobject_cast<QLineEdit*>(control) || qobject_cast<QPlainTextEdit*>(control)) {
        give(control);
    } else {
        for (QObject* c : control->children())
            if (c->isWidgetType()) nameControl(static_cast<QWidget*>(c), name);
    }
}
