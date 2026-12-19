#include "Keys.h"
#include "Notation.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace Keys {

QString name(quint32 vk) {
    if (vk == kNone) return QStringLiteral("None");
    if (isMidiNote(vk)) return QStringLiteral("MIDI %1").arg(Notation::midiName(int(vk - kMidiNote)));
#ifdef Q_OS_WIN
    switch (vk) {
    case VK_SPACE: return QStringLiteral("Space");
    case VK_TAB: return QStringLiteral("Tab");
    case VK_RETURN: return QStringLiteral("Enter");
    case VK_BACK: return QStringLiteral("Backspace");
    case VK_DELETE: return QStringLiteral("Delete");
    case VK_INSERT: return QStringLiteral("Insert");
    case VK_HOME: return QStringLiteral("Home");
    case VK_END: return QStringLiteral("End");
    case VK_PRIOR: return QStringLiteral("Page Up");
    case VK_NEXT: return QStringLiteral("Page Down");
    case VK_LEFT: return QStringLiteral("Left");
    case VK_RIGHT: return QStringLiteral("Right");
    case VK_UP: return QStringLiteral("Up");
    case VK_DOWN: return QStringLiteral("Down");
    case VK_ESCAPE: return QStringLiteral("Esc");
    case VK_PAUSE: return QStringLiteral("Pause");
    case VK_SCROLL: return QStringLiteral("Scroll Lock");
    case VK_ADD: return QStringLiteral("Num +");
    case VK_SUBTRACT: return QStringLiteral("Num -");
    case VK_MULTIPLY: return QStringLiteral("Num *");
    case VK_DIVIDE: return QStringLiteral("Num /");
    case VK_DECIMAL: return QStringLiteral("Num .");
    default: break;
    }
    if (vk >= VK_F1 && vk <= VK_F24) return QStringLiteral("F%1").arg(vk - VK_F1 + 1);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return QStringLiteral("Num %1").arg(vk - VK_NUMPAD0);
    const UINT ch = MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR) & 0x7FFFFFFF;
    if (ch > 32) return QString(QChar(char16_t(ch))).toUpper();
    wchar_t buf[64];
    const LONG scan = LONG(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC)) << 16;
    if (scan && GetKeyNameTextW(scan, buf, 64) > 0) return QString::fromWCharArray(buf);
#endif
    return QStringLiteral("Key 0x%1").arg(vk, 2, 16, QLatin1Char('0')).toUpper();
}

bool isModifier(quint32 vk) {
#ifdef Q_OS_WIN
    switch (vk) {
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
    case VK_MENU: case VK_LMENU: case VK_RMENU:
    case VK_LWIN: case VK_RWIN: case VK_CAPITAL: case VK_NUMLOCK: case VK_APPS:
        return true;
    default: return false;
    }
#else
    Q_UNUSED(vk);
    return false;
#endif
}

bool isNoteKey(quint32 vk) { return (vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'); }

QString validate(quint32 vk) {
    if (vk == kNone) return QStringLiteral("No key was pressed");
    if (vk < 0x08 || vk == 0xFF) return QStringLiteral("Mouse buttons can't be used");
    if (isModifier(vk)) return QStringLiteral("%1 is a modifier key; pick a regular key").arg(name(vk));
    if (isNoteKey(vk)) return QStringLiteral("%1 plays a piano note, so it can't trigger playback").arg(name(vk));
#ifdef Q_OS_WIN
    if (vk == VK_ESCAPE) return QStringLiteral("Esc is reserved for cancelling");
#endif
    return {};
}

}
