#pragma once
#include <QString>

namespace Keys {

constexpr quint32 kDefaultTrigger = 0xBB;
constexpr quint32 kDefaultRestart = 0xDE;
constexpr quint32 kMinus = 0xBD;
constexpr quint32 kRepeat = 0xDB;
constexpr quint32 kPrevious = 0xDD;
constexpr quint32 kPause = 0xDC;
constexpr quint32 kStart = 0x70;
constexpr quint32 kSpace = 0x20;
constexpr quint32 kNone = 0;
constexpr quint32 kMidiNote = 0x10000;
inline bool isMidiNote(quint32 vk) { return vk >= kMidiNote && vk < kMidiNote + 128; }

QString name(quint32 vk);
bool isModifier(quint32 vk);
bool isNoteKey(quint32 vk);
QString validate(quint32 vk);

}
