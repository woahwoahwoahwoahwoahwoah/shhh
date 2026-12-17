#pragma once
#include <QString>

// Windows virtual-key helpers for hotkey bindings.
namespace Keys {

constexpr quint32 kDefaultTrigger = 0xBB; // VK_OEM_PLUS, the '=' key
constexpr quint32 kDefaultRestart = 0xDE; // VK_OEM_7, the '\'' key
constexpr quint32 kMinus = 0xBD;          // VK_OEM_MINUS, '-': plays the next note too
constexpr quint32 kRepeat = 0xDB;         // VK_OEM_4, '[': repeat the current note while held
constexpr quint32 kPrevious = 0xDD;       // VK_OEM_6, ']': back one note
constexpr quint32 kPause = 0xDC;          // VK_OEM_5, '\\': pause / resume
constexpr quint32 kNone = 0;

QString name(quint32 vk);            // "=", "F5", "Space", "Num 0" …
bool isModifier(quint32 vk);
bool isNoteKey(quint32 vk);          // letters and digits play notes in piano games
// Returns an empty string when `vk` may be bound to an action, otherwise the reason it can't.
// (Duplicates and conflicts between actions are checked by Preferences.)
QString validate(quint32 vk);

} // namespace Keys
