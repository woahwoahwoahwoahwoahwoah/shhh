#include "Icons.h"

#include <QGuiApplication>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QRadialGradient>
#include <cmath>
#include <QScreen>
#include <QSvgRenderer>
#include <QtMath>

namespace {
const QHash<QString, QString>& paths() {
    static const QHash<QString, QString> p = {
        {"dashboard", R"(<rect x="3.5" y="3.5" width="7" height="7" rx="1.6"/><rect x="13.5" y="3.5" width="7" height="7" rx="1.6"/><rect x="3.5" y="13.5" width="7" height="7" rx="1.6"/><rect x="13.5" y="13.5" width="7" height="7" rx="3.5"/>)"},
        {"transcribe", R"(<path d="M7 3.5h7l4.5 4.5v11.5a1 1 0 0 1-1 1H7a1 1 0 0 1-1-1v-15a1 1 0 0 1 1-1z"/><path d="M14 3.5V8h4.5"/><path d="M11.2 17.2v-5.4l3.8-1v4.6"/><circle cx="10" cy="17.2" r="1.25"/><circle cx="13.8" cy="15.4" r="1.25"/>)"},
        {"clef", R"(<path d="M10.2 18.7a1.6 1.6 0 1 0 1.5 2.1c1.6-.1 2.4-1.3 2.1-2.9L11.2 5.9C10.9 4.3 11.7 3 12.8 3s1.6 1 1.4 2.4C13.6 9 7 10 7 14.3 7 16.5 8.9 18.2 11.4 18.2s4.3-1.5 4.3-3.5c0-1.8-1.4-3.1-3.1-3.1s-2.9 1.1-2.9 2.5c0 .9.5 1.6 1.3 2"/>)"},
        {"listen", R"(<path d="M5.2 9.4a4.9 4.9 0 1 1 9.8 0c0 4.2-4.4 4.7-4.4 7.8a2.5 2.5 0 0 1-4.9.8"/><path d="M8 9.7a2.1 2.1 0 1 1 3.7 1.4c-.7.8-1.6 1-1.6 2.1"/><path d="M17.2 6.2a7 7 0 0 1 0 6.6M19.7 4.7a10 10 0 0 1 0 9.6"/>)"},
        {"control-panel", R"(<rect x="3.5" y="3.5" width="17" height="17" rx="4"/><path d="M7.5 9h9M7.5 15h9"/><circle cx="10" cy="9" r="1.9" fill="currentColor"/><circle cx="14.5" cy="15" r="1.9" fill="currentColor"/>)"},
        {"record", R"(<circle cx="12" cy="12" r="8.5"/><circle cx="12" cy="12" r="4" fill="currentColor"/>)"},
        {"waveform", R"(<path d="M3.5 12h1M6.5 9.5v5M9.5 6v12M12.5 3.5v17M15.5 7.5v9M18.5 10v4M20.5 12h0"/>)"},
        {"redo", R"(<path d="M15 14.5 19.5 10 15 5.5"/><path d="M19.5 10h-10a5 5 0 0 0 0 10H13"/>)"},
        {"cursor", R"(<path d="M6.5 4.5v13.5l3.6-3.4 2.6 5.4 2.4-1.1-2.5-5.3h5z"/>)"},
        {"magnet", R"(<path d="M5.5 4.5h4v7a2.5 2.5 0 0 0 5 0v-7h4v7a6.5 6.5 0 0 1-13 0z"/><path d="M5.5 8h4M14.5 8h4"/>)"},
        {"chord", R"(<path d="M4 4v16"/><rect x="6.5" y="5" width="10" height="3" rx="1"/><rect x="6.5" y="10.5" width="13" height="3" rx="1"/><rect x="6.5" y="16" width="8" height="3" rx="1"/>)"},
        {"merge", R"(<path d="M4.5 6.5h5l4 5.5-4 5.5h-5"/><path d="M13.5 12h6M17 9.5l2.5 2.5-2.5 2.5"/>)"},
        {"fit", R"(<path d="M4.5 9V4.5H9M15 4.5h4.5V9M19.5 15v4.5H15M9 19.5H4.5V15"/>)"},
        {"compact", R"(<rect x="3.5" y="5" width="17" height="14" rx="2"/><rect x="12" y="11" width="6" height="5.5" rx="1"/>)"},
        {"expand", R"(<path d="M14 4.5h5.5V10M10 19.5H4.5V14M19.5 4.5l-6 6M4.5 19.5l6-6"/>)"},
        {"window-stack", R"(<rect x="3.5" y="7.5" width="13" height="12" rx="2"/><path d="M7.5 7.5V5.5a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2h-2"/>)"},
        {"process", R"(<rect x="6.5" y="6.5" width="11" height="11" rx="2"/><path d="M9.5 3.5v3M14.5 3.5v3M9.5 17.5v3M14.5 17.5v3M3.5 9.5h3M3.5 14.5h3M17.5 9.5h3M17.5 14.5h3"/>)"},
        {"mods", R"(<path d="M12 3.5 4 7.5v9l8 4 8-4v-9z"/><path d="m4 7.5 8 4 8-4M12 11.5v9"/>)"},
        {"configs", R"(<path d="M7 3.5h6.5l4.5 4.5v11a1.5 1.5 0 0 1-1.5 1.5h-9.5A1.5 1.5 0 0 1 5.5 19V5A1.5 1.5 0 0 1 7 3.5z"/><path d="M13.5 3.5V8H18M9 12.5h6M9 16h4"/>)"},
        {"appearance", R"(<path d="M12 3.5a8.5 8.5 0 0 0 0 17c1.2 0 1.8-.8 1.8-1.7 0-1.3-1-1.5-1-2.6 0-.9.7-1.6 1.6-1.6h2.1a4 4 0 0 0 4-4c0-4-3.8-7.1-8.5-7.1z"/><circle cx="8" cy="11" r=".6" fill="currentColor"/><circle cx="11" cy="7.5" r=".6" fill="currentColor"/><circle cx="15.5" cy="8.5" r=".6" fill="currentColor"/>)"},
        {"settings", R"(<path d="M4 7h9M17 7h3M4 17h3M11 17h9"/><circle cx="15" cy="7" r="2"/><circle cx="9" cy="17" r="2"/>)"},
        {"search", R"(<circle cx="11" cy="11" r="6.5"/><path d="m20 20-4.2-4.2"/>)"},
        {"bell", R"(<path d="M6 16.5V11a6 6 0 0 1 12 0v5.5l1.5 1.5h-15z"/><path d="M10 20.5a2.1 2.1 0 0 0 4 0"/>)"},
        {"help", R"(<circle cx="12" cy="12" r="8.5"/><path d="M9.7 9.6a2.4 2.4 0 0 1 4.6.9c0 1.7-2.3 2-2.3 3.4"/><circle cx="12" cy="17" r=".5" fill="currentColor"/>)"},
        {"chevron-down", R"(<path d="m7 10 5 5 5-5"/>)"},
        {"chevron-up", R"(<path d="m7 14 5-5 5 5"/>)"},
        {"chevron-right", R"(<path d="m10 7 5 5-5 5"/>)"},
        {"chevron-left", R"(<path d="m14 7-5 5 5 5"/>)"},
        {"sidebar", R"(<rect x="3.5" y="4.5" width="17" height="15" rx="2.5"/><path d="M9.5 4.5v15"/>)"},
        {"plus", R"(<path d="M12 5.5v13M5.5 12h13"/>)"},
        {"film", R"(<rect x="3.5" y="5" width="17" height="14" rx="2"/><path d="M7.5 5v14M16.5 5v14M3.5 9.7h4M3.5 14.3h4M16.5 9.7h4M16.5 14.3h4"/>)"},
        {"scissors", R"(<circle cx="6.5" cy="6.5" r="2.6"/><circle cx="6.5" cy="17.5" r="2.6"/><path d="M8.6 8.1 19.5 17.5M8.6 15.9 19.5 6.5"/>)"},
        {"user", R"(<circle cx="12" cy="8.5" r="3.5"/><path d="M5 20a7 7 0 0 1 14 0"/>)"},
        {"logout", R"(<path d="M14 4.5h3.5a2 2 0 0 1 2 2v11a2 2 0 0 1-2 2H14"/><path d="m10 16-4-4 4-4M6 12h10"/>)"},
        {"more", R"(<circle cx="6" cy="12" r="1.1" fill="currentColor"/><circle cx="12" cy="12" r="1.1" fill="currentColor"/><circle cx="18" cy="12" r="1.1" fill="currentColor"/>)"},
        {"check", R"(<path d="m5 12.5 4.5 4.5L19 7.5"/>)"},
        {"check-circle", R"(<circle cx="12" cy="12" r="8.5"/><path d="m8.5 12.2 2.4 2.4 4.6-4.8"/>)"},
        {"circle", R"(<circle cx="12" cy="12" r="8.5"/>)"},
        {"x", R"(<path d="M6.5 6.5l11 11M17.5 6.5l-11 11"/>)"},
        {"sparkle", R"(<path d="M12 3.5c.6 4.4 2.6 6.9 7.5 8.5-4.9 1.6-6.9 4.1-7.5 8.5-.6-4.4-2.6-6.9-7.5-8.5 4.9-1.6 6.9-4.1 7.5-8.5z"/>)"},
        {"clock", R"(<circle cx="12" cy="12" r="8.5"/><path d="M12 7.5V12l3 2"/>)"},
        {"arrow-up-right", R"(<path d="M7.5 16.5 16.5 7.5M9 7.5h7.5V15"/>)"},
        {"link", R"(<path d="M10 13.5a4 4 0 0 0 5.8.1l3-3a4.1 4.1 0 0 0-5.8-5.8l-1.6 1.6M14 10.5a4 4 0 0 0-5.8-.1l-3 3a4.1 4.1 0 0 0 5.8 5.8l1.6-1.6"/>)"},
        {"pen", R"(<path d="M14.5 5.5l4 4L9 19H5v-4z"/><path d="m12.5 7.5 4 4"/>)"},
        {"upload", R"(<path d="M12 15V4.5M7.5 9 12 4.5 16.5 9"/><path d="M4.5 15v3a2 2 0 0 0 2 2h11a2 2 0 0 0 2-2v-3"/>)"},
        {"download", R"(<path d="M12 4.5V15M7.5 10.5 12 15l4.5-4.5"/><path d="M4.5 15v3a2 2 0 0 0 2 2h11a2 2 0 0 0 2-2v-3"/>)"},
        {"folder", R"(<path d="M3.5 7.5a2 2 0 0 1 2-2h3.6a1.5 1.5 0 0 1 1.1.45L11.8 7.5h6.7a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2z"/>)"},
        {"keyboard", R"(<rect x="2.5" y="6" width="19" height="12" rx="2.5"/><path d="M7 10h.01M10.5 10h.01M14 10h.01M17.5 10h.01M8 14h8"/>)"},
        {"info", R"(<circle cx="12" cy="12" r="8.5"/><path d="M12 11v5.5"/><circle cx="12" cy="7.8" r=".5" fill="currentColor"/>)"},
        {"monitor", R"(<rect x="3" y="4.5" width="18" height="12" rx="2"/><path d="M9 20h6M12 16.5V20"/>)"},
        {"shield", R"(<path d="M12 3.5 5 6v5.5c0 4.3 3 7.6 7 9 4-1.4 7-4.7 7-9V6z"/>)"},
        {"play", R"(<path d="M8 5.5v13l10.5-6.5z"/>)"},
        {"refresh", R"(<path d="M19.5 12a7.5 7.5 0 1 1-2.2-5.3"/><path d="M19.5 4.5v4h-4"/>)"},
        {"trash", R"(<path d="M4.5 7h15M9.5 7V4.5h5V7M6.5 7l1 12.5a1.5 1.5 0 0 0 1.5 1.5h6a1.5 1.5 0 0 0 1.5-1.5l1-12.5"/>)"},
        {"copy", R"(<rect x="8.5" y="8.5" width="11" height="11" rx="2"/><path d="M15.5 8.5V6a1.5 1.5 0 0 0-1.5-1.5H6A1.5 1.5 0 0 0 4.5 6v8A1.5 1.5 0 0 0 6 15.5h2.5"/>)"},
        {"power", R"(<path d="M12 3.5v8"/><path d="M7 6.5a7 7 0 1 0 10 0"/>)"},
        {"save", R"(<path d="M5.5 3.5h10l3 3v12a2 2 0 0 1-2 2h-11a2 2 0 0 1-2-2v-13a2 2 0 0 1 2-2z"/><path d="M8 3.5v5h7v-5M8 20.5v-6h8v6"/>)"},
        {"font", R"(<path d="M5 19 11 5h2l6 14M7.5 13.5h9"/>)"},
        {"image", R"(<rect x="3.5" y="4.5" width="17" height="15" rx="2.5"/><circle cx="9" cy="10" r="1.8"/><path d="m20.5 16-5-5-9 8.5"/>)"},
        {"sound", R"(<path d="M4.5 9.5h3l4.5-4v13l-4.5-4h-3z"/><path d="M15.5 9a4 4 0 0 1 0 6M18 6.5a7.5 7.5 0 0 1 0 11"/>)"},
        {"layers", R"(<path d="M12 3.5 3.5 8 12 12.5 20.5 8z"/><path d="m3.5 12 8.5 4.5 8.5-4.5"/><path d="m3.5 16 8.5 4.5 8.5-4.5"/>)"},
        {"undo", R"(<path d="M9 14.5 4.5 10 9 5.5"/><path d="M4.5 10h10a5 5 0 0 1 0 10H11"/>)"},
        {"sheets", R"(<path d="M7 3.5h10a1.5 1.5 0 0 1 1.5 1.5v14a1.5 1.5 0 0 1-1.5 1.5H7A1.5 1.5 0 0 1 5.5 19V5A1.5 1.5 0 0 1 7 3.5z"/><path d="M14.2 7.5v6.6"/><circle cx="12.3" cy="14.3" r="1.9"/><path d="m14.2 7.5 2.3 1"/>)"},
        {"gear", R"(<path d="M12.22 2.5h-.44a1.8 1.8 0 0 0-1.8 1.8v.16a1.8 1.8 0 0 1-.9 1.56l-.39.22a1.8 1.8 0 0 1-1.8 0l-.13-.07a1.8 1.8 0 0 0-2.46.66l-.22.38a1.8 1.8 0 0 0 .66 2.46l.13.09a1.8 1.8 0 0 1 .9 1.55v.46a1.8 1.8 0 0 1-.9 1.57l-.13.08a1.8 1.8 0 0 0-.66 2.46l.22.38a1.8 1.8 0 0 0 2.46.66l.13-.07a1.8 1.8 0 0 1 1.8 0l.39.22a1.8 1.8 0 0 1 .9 1.56v.16a1.8 1.8 0 0 0 1.8 1.8h.44a1.8 1.8 0 0 0 1.8-1.8v-.16a1.8 1.8 0 0 1 .9-1.56l.39-.22a1.8 1.8 0 0 1 1.8 0l.13.07a1.8 1.8 0 0 0 2.46-.66l.22-.39a1.8 1.8 0 0 0-.66-2.46l-.13-.07a1.8 1.8 0 0 1-.9-1.57v-.45a1.8 1.8 0 0 1 .9-1.57l.13-.08a1.8 1.8 0 0 0 .66-2.46l-.22-.38a1.8 1.8 0 0 0-2.46-.66l-.13.07a1.8 1.8 0 0 1-1.8 0l-.39-.22a1.8 1.8 0 0 1-.9-1.56V4.3a1.8 1.8 0 0 0-1.8-1.8z"/><circle cx="12" cy="12" r="2.8"/>)"},
        {"stop", R"(<rect x="6.5" y="6.5" width="11" height="11" rx="2"/>)"},
        {"piano", R"(<rect x="3.5" y="5" width="17" height="14" rx="2"/><path d="M9 13v6M15 13v6"/><rect x="7.5" y="5" width="3" height="8" rx=".6" fill="currentColor"/><rect x="13.5" y="5" width="3" height="8" rx=".6" fill="currentColor"/>)"},
        {"target", R"(<circle cx="12" cy="12" r="8.5"/><circle cx="12" cy="12" r="4.5"/><circle cx="12" cy="12" r=".9" fill="currentColor"/>)"},
        {"transpose", R"(<path d="M7.5 19V5M4.5 8l3-3 3 3M16.5 5v14M13.5 16l3 3 3-3"/>)"},
        {"minus", R"(<path d="M5.5 12h13"/>)"},
        {"activity", R"(<path d="M3 12h3.5l2.5-6.5 5 13 2.5-6.5H21"/>)"},
        {"star", R"(<path d="m12 3.8 2.5 5.1 5.6.8-4 3.9.9 5.6L12 16.6l-5 2.6.9-5.6-4-3.9 5.6-.8z"/>)"},
        {"star-filled", R"(<path d="m12 3.8 2.5 5.1 5.6.8-4 3.9.9 5.6L12 16.6l-5 2.6.9-5.6-4-3.9 5.6-.8z" fill="currentColor"/>)"},
        {"pause", R"(<rect x="7" y="5.5" width="3.2" height="13" rx="1"/><rect x="13.8" y="5.5" width="3.2" height="13" rx="1"/>)"},
        {"repeat", R"(<path d="M4.5 11V9.5a3 3 0 0 1 3-3h12M16.5 3.5l3 3-3 3"/><path d="M19.5 13v1.5a3 3 0 0 1-3 3h-12M7.5 20.5l-3-3 3-3"/>)"},
        {"skip-back", R"(<path d="M6.5 5.5v13"/><path d="M18 6v12l-8.5-6z"/>)"},
        {"skip-forward", R"(<path d="M17.5 5.5v13"/><path d="M6 6v12l8.5-6z"/>)"},
        {"list", R"(<path d="M9 6.5h11M9 12h11M9 17.5h11"/><circle cx="4.8" cy="6.5" r=".9" fill="currentColor"/><circle cx="4.8" cy="12" r=".9" fill="currentColor"/><circle cx="4.8" cy="17.5" r=".9" fill="currentColor"/>)"},
        {"grid", R"(<rect x="4" y="4" width="6.5" height="6.5" rx="1.4"/><rect x="13.5" y="4" width="6.5" height="6.5" rx="1.4"/><rect x="4" y="13.5" width="6.5" height="6.5" rx="1.4"/><rect x="13.5" y="13.5" width="6.5" height="6.5" rx="1.4"/>)"},
        {"library", R"(<rect x="4" y="4.5" width="4.5" height="15" rx="1"/><rect x="8.5" y="4.5" width="4.5" height="15" rx="1"/><path d="m14.2 6.2 3.2-.9a.8.8 0 0 1 1 .55l3.1 11.6a.8.8 0 0 1-.55 1l-2.6.7a.8.8 0 0 1-1-.55z"/>)"},
        {"midi", R"(<circle cx="12" cy="12" r="8.5"/><circle cx="7.6" cy="12.4" r=".9" fill="currentColor"/><circle cx="8.9" cy="9.2" r=".9" fill="currentColor"/><circle cx="12" cy="7.9" r=".9" fill="currentColor"/><circle cx="15.1" cy="9.2" r=".9" fill="currentColor"/><circle cx="16.4" cy="12.4" r=".9" fill="currentColor"/><path d="M10.3 20.2v-2a1 1 0 0 1 1-1h1.4a1 1 0 0 1 1 1v2"/>)"},
        {"history", R"(<path d="M4.5 12a7.5 7.5 0 1 0 2.2-5.3L4.5 9"/><path d="M4.5 4.5V9H9"/><path d="M12 8v4.2l2.8 1.8"/>)"},
        {"chart", R"(<path d="M4.5 4.5v15h15"/><path d="M8.5 15.5v-4M12.5 15.5V8M16.5 15.5v-6"/>)"},
        {"command", R"(<path d="M9 9V6.5a2.5 2.5 0 1 0-2.5 2.5H9zm0 0h6m-6 0v6m6-6V6.5A2.5 2.5 0 1 1 17.5 9H15zm0 0v6m0 0h-6m6 0v2.5a2.5 2.5 0 1 0 2.5-2.5H15zm-6 0v2.5A2.5 2.5 0 1 1 6.5 15H9z"/>)"},
        {"focus", R"(<path d="M4.5 9V6a1.5 1.5 0 0 1 1.5-1.5h3M15 4.5h3A1.5 1.5 0 0 1 19.5 6v3M19.5 15v3a1.5 1.5 0 0 1-1.5 1.5h-3M9 19.5H6A1.5 1.5 0 0 1 4.5 18v-3"/>)"},
        {"window", R"(<rect x="3.5" y="5" width="17" height="14" rx="2"/><path d="M3.5 9h17"/><path d="M6.5 7h.01M9 7h.01"/>)"},
        {"puzzle", R"(<path d="M10 4.5a2 2 0 0 1 4 0V6h3.5A1.5 1.5 0 0 1 19 7.5V11h-1.5a2 2 0 0 0 0 4H19v3.5a1.5 1.5 0 0 1-1.5 1.5H14v-1.5a2 2 0 0 0-4 0V20H6.5A1.5 1.5 0 0 1 5 18.5V15h1.5a2 2 0 0 0 0-4H5V7.5A1.5 1.5 0 0 1 6.5 6H10z"/>)"},
        {"archive", R"(<rect x="3.5" y="4.5" width="17" height="4.5" rx="1.3"/><path d="M5 9v9a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2V9M10 13h4"/>)"},
        {"tag", R"(<path d="M3.5 12.3V5a1.5 1.5 0 0 1 1.5-1.5h7.3l8.2 8.2a1.5 1.5 0 0 1 0 2.1l-6.2 6.2a1.5 1.5 0 0 1-2.1 0z"/><circle cx="8" cy="8" r="1.3"/>)"},
        {"arrow-up", R"(<path d="M12 19V5M6.5 10.5 12 5l5.5 5.5"/>)"},
        {"arrow-down", R"(<path d="M12 5v14M6.5 13.5 12 19l5.5-5.5"/>)"},
        {"eye", R"(<path d="M2.5 12S6 5.5 12 5.5 21.5 12 21.5 12 18 18.5 12 18.5 2.5 12 2.5 12z"/><circle cx="12" cy="12" r="2.8"/>)"},
        {"eye-off", R"(<path d="M4 4l16 16"/><path d="M10 6c.6-.2 1.3-.3 2-.3 6 0 9.5 6.3 9.5 6.3a15 15 0 0 1-2.6 3.3M6.3 7.6A15 15 0 0 0 2.5 12S6 18.3 12 18.3c1.6 0 3-.4 4.2-1"/>)"},
        {"compare", R"(<rect x="3.5" y="4.5" width="7" height="15" rx="1.5"/><rect x="13.5" y="4.5" width="7" height="15" rx="1.5"/>)"},
        {"calendar", R"(<rect x="3.5" y="5" width="17" height="15" rx="2"/><path d="M3.5 9.5h17M8 3v4M16 3v4"/>)"},
        {"grip", R"(<circle cx="9" cy="7" r=".9" fill="currentColor"/><circle cx="15" cy="7" r=".9" fill="currentColor"/><circle cx="9" cy="12" r=".9" fill="currentColor"/><circle cx="15" cy="12" r=".9" fill="currentColor"/><circle cx="9" cy="17" r=".9" fill="currentColor"/><circle cx="15" cy="17" r=".9" fill="currentColor"/>)"},
        {"flag", R"(<path d="M5.5 20.5V4.5M5.5 4.5h11l-2 4 2 4h-11"/>)"},
        {"pin", R"(<path d="M9 3.5h6M10 3.5v6l-3.2 3.6h10.4L14 9.5v-6M12 13.1v7.4"/>)"},
        {"layout-side", R"(<rect x="3.5" y="5" width="10.5" height="14" rx="2"/><rect x="15.5" y="5" width="5" height="14" rx="1.5"/>)"},
        {"layout-stack", R"(<rect x="3.5" y="4" width="17" height="9.5" rx="2"/><rect x="3.5" y="15.5" width="17" height="4.5" rx="1.5"/>)"},
        {"layout", R"(<rect x="3.5" y="4.5" width="17" height="15" rx="2"/><path d="M9.5 4.5v15M9.5 11h11"/>)"},
        {"bars", R"(<path d="M5 20.5v-6M10 20.5V9M15 20.5v-9M20 20.5V4.5"/>)"},
        {"metronome", R"(<path d="M16.75 15.7l.7 2.9a1.5 1.5 0 0 1-1.46 1.9H8.01a1.5 1.5 0 0 1-1.46-1.9L9.75 5.1a2.3 2.3 0 0 1 4.5 0l.7 3"/><path d="M12 16.4l6.3-8.7"/><circle cx="19.1" cy="6.6" r="1.35"/><path d="M7.2 16.4H12"/>)"},
        {"brackets", R"(<path d="M8 4.5H5.5a1 1 0 0 0-1 1v13a1 1 0 0 0 1 1H8M16 4.5h2.5a1 1 0 0 1 1 1v13a1 1 0 0 1-1 1H16"/><circle cx="9.6" cy="12" r="1.05" fill="currentColor" stroke="none"/><circle cx="14.4" cy="12" r="1.05" fill="currentColor" stroke="none"/>)"},
        {"tempo-curve", R"(<circle cx="18.4" cy="5.6" r="2.1"/><circle cx="5.6" cy="18.4" r="2.1"/><path d="M5.6 16.3A10.7 10.7 0 0 1 16.3 5.6"/>)"},
        {"die", R"(<rect x="4.5" y="4.5" width="15" height="15" rx="2.6"/><circle cx="8.6" cy="15.4" r="1.25" fill="currentColor" stroke="none"/><circle cx="12" cy="12" r="1.25" fill="currentColor" stroke="none"/><circle cx="15.4" cy="8.6" r="1.25" fill="currentColor" stroke="none"/>)"},
        {"limits", R"(<path d="M4.5 5.5v13M19.5 5.5v13M8 12h8M10.4 9.5 7.9 12l2.5 2.5M13.6 9.5l2.5 2.5-2.5 2.5"/>)"},
        {"note-length", R"(<rect x="3.5" y="12.5" width="17" height="6.5" rx="1.2"/><path d="M3.5 5v4.4M20.5 5v4.4M3.5 7.2h17"/>)"},
        {"rest", R"(<path d="M9.4 3.6l5.2 5.9c-2.5 2-2.6 3.8.2 7-3.1-1.2-5.6-.3-5.1 1.8.2.9.8 1.6 1.6 2.2"/><path d="M10.6 6.2l3.3 5.4c.2-1 .6-1.6 1.2-2.2z" fill="currentColor"/>)"},
        {"spread", R"(<rect x="3.5" y="15.4" width="13" height="3.2" rx="1" fill="currentColor" stroke="none"/><rect x="7.2" y="10.4" width="11" height="3.2" rx="1" fill="currentColor" stroke="none"/><rect x="10.9" y="5.4" width="9.6" height="3.2" rx="1" fill="currentColor" stroke="none"/>)"},
        {"keypress", R"(<rect x="4.5" y="12" width="15" height="8.5" rx="2"/><path d="M12 3.5v5.4M9.4 6.5 12 9.1l2.6-2.6"/>)"},
        {"tie", R"(<ellipse cx="6.1" cy="14.2" rx="2.5" ry="1.8" fill="currentColor" stroke="none"/><ellipse cx="16.7" cy="14.2" rx="2.5" ry="1.8" fill="currentColor" stroke="none"/><path d="M8.4 14V4.5M19 14V4.5"/><path d="M6.2 18.4c3 2.4 7.4 2.4 10.4 0"/>)"},
        {"steps", R"(<path d="M3.5 16.5h3v-9h3.2v9h5.2v-9h2.4v9h3.2"/>)"},
        {"split", R"(<path d="M12 20.5v-5.6a4 4 0 0 0-1.17-2.83L4.2 5.2M19.8 5.2l-5 5M15.4 4.5h5v5M8.6 4.5h-5v5"/>)"},
        {"reprise", R"(<circle cx="6.7" cy="9.2" r="1.35" fill="currentColor" stroke="none"/><circle cx="6.7" cy="14.8" r="1.35" fill="currentColor" stroke="none"/><path d="M11.4 4.5v15"/><rect x="15" y="4" width="3.8" height="16" rx=".8" fill="currentColor" stroke="none"/>)"},
        {"segments", R"(<path d="M3.5 5v14M20.5 5v14"/><rect x="6.6" y="8.2" width="4.2" height="7.6" rx=".8"/><rect x="13" y="7.4" width="5" height="9.2" rx="1" fill="currentColor" stroke="none"/>)"},
        {"hairpin", R"(<path d="M20.3 6 3.7 12l16.6 6"/>)"},
        {"faders", R"(<path d="M6 4v16M12 4v16M18 4v16"/><rect x="3.7" y="13" width="4.6" height="3.4" rx=".9" fill="currentColor" stroke="none"/><rect x="9.7" y="6.4" width="4.6" height="3.4" rx=".9" fill="currentColor" stroke="none"/><rect x="15.7" y="10.6" width="4.6" height="3.4" rx=".9" fill="currentColor" stroke="none"/>)"},
        {"finger", R"(<path d="M8.3 13.4V5.1a1.6 1.6 0 0 1 3.2 0v5.6M11.5 10.2a1.5 1.5 0 0 1 3 0v1M14.5 10.9a1.5 1.5 0 0 1 3 0v1M17.5 11.9a1.45 1.45 0 0 1 2.9 0v3.6a5 5 0 0 1-5 5h-2.6a5 5 0 0 1-4.2-2.3L5 14.3a1.45 1.45 0 0 1 2.3-1.75l1 1.1"/>)"},
        {"book", R"(<path d="M12 7.3v12.4M12 7.3C10.5 5.7 8.5 5 5 5a1.2 1.2 0 0 0-1.2 1.2v10.5A1.2 1.2 0 0 0 5 17.9c3.3 0 5.5.4 7 1.8 1.5-1.4 3.7-1.8 7-1.8a1.2 1.2 0 0 0 1.2-1.2V6.2A1.2 1.2 0 0 0 19 5c-3.5 0-5.5.7-7 2.3z"/>)"},
        {"lifebuoy", R"(<circle cx="12" cy="12" r="8.5"/><circle cx="12" cy="12" r="3.6"/><path d="m6 6 3.45 3.45M14.55 14.55 18 18M18 6l-3.45 3.45M9.45 14.55 6 18"/>)"},
        {"wand", R"(<path d="M4.8 19.2 14.6 9.4M12.4 11.6l1.9 1.9"/><path d="M14 3.8v3.4M12.3 5.5h3.4M19 10.4v3M17.5 11.9h3M19.2 4.3v2.2M18.1 5.4h2.2"/>)"},
        {"pedal", R"(<path d="M7 4.5h10M12 4.5v5M8.6 19.5c-1.1-5.4 0-10 3.4-10s4.5 4.6 3.4 10z"/>)"},
        {"loudness", R"(<path d="M4.8 19.5V15M9.6 19.5V9.5M14.4 19.5v-14M19.2 19.5V12"/>)"},
        {"wobble", R"(<path d="M3.5 12.2c1.8-4.6 3.9-4.6 5.7 0s3.9 4.6 5.7 0 3.6-4.4 5.6-1.6"/>)"},
        {"playhead", R"(<rect x="3.5" y="5.4" width="8" height="4" rx="1" fill="currentColor" stroke="none"/><rect x="5.9" y="14.6" width="8" height="4" rx="1" fill="currentColor" stroke="none"/><path d="M18 3.8v16.4M16 3.8h4M16 20.2h4"/>)"},
    };
    return p;
}

qreal deviceRatio() {
    QScreen* s = QGuiApplication::primaryScreen();
    return std::max<qreal>(2.0, s ? s->devicePixelRatio() : 1.0);
}
}

namespace Icons {

QPixmap pixmap(const QString& name, const QColor& color, int size, double stroke) {
    static QHash<QString, QPixmap> cache;
    const qreal dpr = deviceRatio();
    const QString key = QStringLiteral("%1|%2|%3|%4|%5|%6").arg(name, color.name()).arg(qRound(color.alphaF() * 100))
                            .arg(size).arg(stroke).arg(dpr);
    if (auto it = cache.constFind(key); it != cache.constEnd())
        return *it;
    if (cache.size() > 2000)
        cache.clear();

    const QString rgb = color.name();
    QString body = paths().value(name, paths().value("circle"));
    body.replace("currentColor", rgb);
    const QString svg = QStringLiteral(
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="%1" stroke-opacity="%2" )"
        R"(fill-opacity="%2" stroke-width="%3" stroke-linecap="round" stroke-linejoin="round">%4</svg>)")
                            .arg(rgb).arg(color.alphaF(), 0, 'f', 3).arg(stroke).arg(body);
    QSvgRenderer renderer(svg.toUtf8());
    const int px = qRound(size * dpr);
    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    renderer.render(&p, QRectF(0, 0, px, px));
    p.end();
    pm.setDevicePixelRatio(dpr);
    cache.insert(key, pm);
    return pm;
}

QIcon icon(const QString& name, const QColor& color, int size) { return QIcon(pixmap(name, color, size)); }

QIcon blank(int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    return QIcon(pm);
}

void draw(QPainter& p, const QString& name, const QColor& color, double x, double y, int size, double stroke) {
    p.drawPixmap(QPointF(x, y), pixmap(name, color, size, stroke));
}

}

namespace Logo {

namespace {
QPainterPath spine() {
    QPainterPath s;
    s.moveTo(5.2, 17.6);
    s.cubicTo(7.2, 20.6, 17.6, 20.9, 17.9, 15.9);
    s.cubicTo(18.2, 12.0, 6.0, 12.9, 6.1, 8.3);
    s.cubicTo(6.2, 4.0, 14.6, 3.2, 17.4, 5.9);
    return s;
}
}

void paint(QPainter& p, const QRectF& r, const QColor& ink) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const double u = std::min(r.width(), r.height()) / 24.0;
    p.translate(r.center().x() - 12 * u, r.center().y() - 12 * u);
    p.scale(u, u);

    const QPainterPath path = spine();
    constexpr int steps = 140;
    QPointF prev = path.pointAtPercent(0);
    for (int i = 1; i <= steps; ++i) {
        const double t = double(i) / steps;
        const QPointF pt = path.pointAtPercent(t);
        const double ease = 1.0 - std::pow(1.0 - t, 1.6);
        const double w = 0.55 + 1.75 * ease;
        p.setPen(QPen(ink, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(prev, pt);
        prev = pt;
    }

    const QPointF end = path.pointAtPercent(1.0);
    const double angle = path.angleAtPercent(1.0);
    p.translate(end);
    p.rotate(-angle);
    QPainterPath head;
    head.moveTo(-0.6, -1.25);
    head.cubicTo(1.2, -1.75, 3.1, -1.05, 3.25, 0.0);
    head.cubicTo(3.1, 1.05, 1.2, 1.75, -0.6, 1.25);
    head.closeSubpath();
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    p.drawPath(head);

    p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
    p.setBrush(Qt::black);
    p.drawEllipse(QPointF(1.55, -0.45), 0.36, 0.36);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);

    QPen tongue(ink, 0.32, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(tongue);
    p.setBrush(Qt::NoBrush);
    QPainterPath t;
    t.moveTo(3.2, 0.0);
    t.lineTo(4.4, 0.0);
    t.moveTo(4.4, 0.0);
    t.lineTo(5.1, -0.55);
    t.moveTo(4.4, 0.0);
    t.lineTo(5.1, 0.55);
    p.drawPath(t);
    p.restore();
}

void paintAnimated(QPainter& p, const QRectF& r, const QColor& ink, const QColor& eye, const SerpentPose& pose) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const double u = std::min(r.width(), r.height()) / 24.0;
    p.translate(r.center().x() - 12 * u, r.center().y() - 12 * u);
    p.scale(u, u);
    const QPainterPath path = spine();
    const double reveal = std::clamp(pose.reveal, 0.0, 1.0);

    auto at = [&](double s) {
        const QPointF pt = path.pointAtPercent(s);
        if (pose.waveAmp == 0.0) return pt;
        const double a = qDegreesToRadians(path.angleAtPercent(s));
        const QPointF normal(std::sin(a), std::cos(a));
        const double env = std::sin(M_PI * s);
        return pt + normal * (pose.waveAmp * env * std::sin(pose.wavePhase - s * 2 * M_PI * 1.3));
    };

    constexpr int steps = 160;
    const int drawn = int(std::round(steps * reveal));
    QPointF prev = at(0.0);
    for (int i = 1; i <= drawn; ++i) {
        const double t = double(i) / steps;
        const QPointF pt = at(t);
        const double ease = 1.0 - std::pow(1.0 - t, 1.6);
        p.setPen(QPen(ink, 0.55 + 1.75 * ease, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(prev, pt);
        prev = pt;
    }
    if (reveal > 0.0 && reveal < 1.0) {
        QRadialGradient glint(prev, 2.6);
        QColor c = ink;
        c.setAlphaF(0.45f * float(1.0 - reveal * reveal));
        glint.setColorAt(0, c);
        c.setAlphaF(0);
        glint.setColorAt(1, c);
        p.setPen(Qt::NoPen);
        p.setBrush(glint);
        p.drawEllipse(prev, 2.6, 2.6);
    }

    if (pose.head > 0.0) {
        const QPointF end = at(1.0);
        p.translate(end);
        p.rotate(-path.angleAtPercent(1.0));
        const double h = std::clamp(pose.head, 0.0, 1.2);
        p.scale(0.55 + 0.45 * h, 0.55 + 0.45 * h);
        p.setOpacity(std::min(1.0, h));
        QPainterPath head;
        head.moveTo(-0.6, -1.25);
        head.cubicTo(1.2, -1.75, 3.1, -1.05, 3.25, 0.0);
        head.cubicTo(3.1, 1.05, 1.2, 1.75, -0.6, 1.25);
        head.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        p.drawPath(head);
        p.setBrush(eye);
        p.drawEllipse(QPointF(1.55, -0.45), 0.36, 0.36);
        const double tg = std::clamp(pose.tongue, 0.0, 1.0);
        if (tg > 0.01) {
            p.setPen(QPen(ink, 0.32, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            const double tip = 3.2 + 1.2 * tg, fork = 0.7 * tg, spread = 0.55 * tg;
            QPainterPath t;
            t.moveTo(3.2, 0.0);
            t.lineTo(tip, 0.0);
            t.lineTo(tip + fork, -spread);
            t.moveTo(tip, 0.0);
            t.lineTo(tip + fork, spread);
            p.drawPath(t);
        }
    }
    p.restore();
}

QPixmap pixmap(int size, const QColor& ink, qreal dpr) {
    QPixmap pm(qRound(size * dpr), qRound(size * dpr));
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    paint(p, QRectF(0, 0, pm.width(), pm.height()), ink);
    p.end();
    pm.setDevicePixelRatio(dpr);
    return pm;
}

void draw(QPainter& p, const QRectF& rect, const QColor& ink) {
    const QTransform on = p.deviceTransform();
    const double scale = std::hypot(on.m11(), on.m12());
    if (rect.isEmpty() || scale <= 0) return;
    const int size = int(std::ceil(std::max(rect.width(), rect.height())));
    const double dpr = std::max(2.0, scale);
    const QString key = QStringLiteral("shhh-logo %1 %2 %3").arg(size).arg(dpr, 0, 'f', 2).arg(ink.rgba(), 8, 16);
    QPixmap pm;
    if (!QPixmapCache::find(key, &pm)) {
        pm = pixmap(size, ink, dpr);
        QPixmapCache::insert(key, pm);
    }
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawPixmap(rect, pm, QRectF(0, 0, pm.width(), pm.height()));
    p.restore();
}

QPixmap appIcon(int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x0F, 0x10, 0x12));
    p.drawRoundedRect(QRectF(0, 0, size, size), size * 0.24, size * 0.24);
    p.drawPixmap(QRectF(size * 0.14, size * 0.14, size * 0.72, size * 0.72),
                 pixmap(size, Qt::white, 1.0), QRectF(0, 0, size, size));
    p.end();
    return pm;
}

}
