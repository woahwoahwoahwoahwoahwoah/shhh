// Each key of a chord or a group for its own length: kept by the import, played, shown and
// exported; an option (on by default); sheets made before it play exactly as they did.
// SHHH_TEST_ONLY=update, SHHH_UPDATE_ONLY=chords.

struct MidiNote { int at, length, pitch; };   // ms

// A one-track MIDI file where a tick is a millisecond.
static QByteArray midiOfNotes(const QVector<MidiNote>& notes) {
    auto vlq = [](QByteArray& out, quint32 v) {
        quint8 buf[5];
        int n = 0;
        buf[n++] = v & 0x7F;
        while ((v >>= 7)) buf[n++] = quint8(0x80 | (v & 0x7F));
        while (n) out.append(char(buf[--n]));
    };
    struct Ev { int tick; QByteArray bytes; };
    QVector<Ev> evs;
    for (const MidiNote& n : notes) {
        evs.push_back({n.at, QByteArray(1, char(0x90)) + char(n.pitch) + char(88)});
        evs.push_back({n.at + n.length, QByteArray(1, char(0x80)) + char(n.pitch) + char(0)});
    }
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) {
        return a.tick != b.tick ? a.tick < b.tick : quint8(a.bytes[0]) < quint8(b.bytes[0]);   // a key comes up before it's struck again
    });
    QByteArray track;
    int last = 0;
    for (const Ev& e : evs) { vlq(track, quint32(e.tick - last)); last = e.tick; track.append(e.bytes); }
    track.append(QByteArray("\x00\xFF\x2F\x00", 4));
    return midiFile({track}, 500);   // 120 beats a minute, 500 ticks each
}

static Midi::Conversion importNotes(const QVector<MidiNote>& notes, bool runs = false) {
    Midi::File f;
    QString err;
    CHECK(Midi::parse(midiOfNotes(notes), &f, &err));
    Midi::Options o;
    o.brackets.runs = runs;
    return Midi::convert(f, o, "chords.mid");
}

// How it plays: in its file's own time (`original`), or with Automatic's own settings.
static Timing::Plan chordPlan(const QString& text, const QJsonObject& timing, bool own = true, bool original = true, int speed = 100,
                              const AutoProfile* automatic = nullptr) {
    static SheetPlan::Prepared prep;
    prep = SheetPlan::prepare(text, timing, 0);
    Timing::Input in;
    in.text = text;
    in.sheet = &prep.played;
    in.source = prep.source;
    in.sourceIndex = prep.sourceIndex;
    in.automatic = automatic ? *automatic : HumanizerStore::builtinAuto().first();
    in.original = original;
    in.speedPercent = speed;
    in.keyLengths = own;
    return Timing::resolve(in);
}

using Lengths = QVector<QVector<int>>;

static QVector<int> storedLengths(const QJsonObject& timing, int event) {
    QVector<int> out;
    for (const QJsonValue& v : timing.value("events").toArray().at(event).toObject().value("l").toArray()) out << int(std::llround(v.toDouble() / 1000.0));
    return out;
}

// A version 2 sheet's timing: one length for a chord, as they were saved before.
static QJsonObject olderTiming(QJsonObject timing) {
    QJsonArray events;
    for (const QJsonValue& v : timing.value("events").toArray()) {
        QJsonObject e = v.toObject();
        e.remove("l");
        events.append(e);
    }
    timing["events"] = events;
    timing["version"] = 2;
    return timing;
}

static void testChordImport() {
    section("chords: each key's own length kept from a MIDI file, in the plan, in note edits and in the file exported again");
    // C4 E4 G4 together, let go at different times; D4; C4 E4 of the same length.
    const QVector<MidiNote> notes{{0, 1000, 60}, {0, 250, 64}, {0, 600, 67}, {1200, 300, 62}, {1600, 350, 60}, {1600, 350, 64}};
    const Midi::Conversion c = importNotes(notes);
    CHECK_EQ(c.text, QString("[tuo] y [tu]"));
    CHECK_EQ(c.timing.value("version").toInt(), Timing::kKeyLengths);
    CHECK(storedLengths(c.timing, 0) == (QVector<int>{1000, 250, 600}));
    CHECK(storedLengths(c.timing, 1).isEmpty() && storedLengths(c.timing, 2).isEmpty());   // nothing to tell apart
    CHECK_EQ(int(c.timing.value("events").toArray().at(0).toObject().value("d").toDouble()), 1000000);
    const Timing::SourceTiming src = Timing::sourceFor(c.timing, c.text, 3);
    CHECK(src.valid && src.keyLengths && src.keyHeldUs.value(0) == (QVector<qint64>{1000000, 250000, 600000}));

    Timing::Plan plan = chordPlan(c.text, c.timing);
    CHECK_EQ(int(plan.notes.size()), 3);
    CHECK(plan.notes[0].keyDurationMs == (Lengths{{1000, 250, 600}}));
    CHECK(plan.notes[0].durationMs == 1000 && plan.notes[0].automatic.holdMs == 1000);
    CHECK(plan.notes[0].automatic.keyHoldMs == (Lengths{{1000, 250, 600}}));
    CHECK(plan.notes[0].automatic.holdOf(0, 1) == 250 && plan.notes[0].automatic.endMs() == 1000);
    CHECK(plan.notes[2].automatic.keyHoldMs.isEmpty() && plan.notes[2].automatic.holdMs == 350);
    plan = chordPlan(c.text, c.timing, true, true, 200);   // twice as fast: half as long
    CHECK(plan.notes[0].automatic.keyHoldMs == (Lengths{{500, 125, 300}}));
    // Note Configuration with notes as written (the default): the same lengths.
    plan = chordPlan(c.text, c.timing, true, false);
    CHECK(plan.notes[0].keyDurationMs == (Lengths{{1000, 250, 600}}) && plan.notes[0].automatic.holdOf(0, 1) == 250 && plan.notes[0].automatic.holdOf(0, 2) == 600);
    // Another note length there: one for the chord, as that setting says.
    {
        AutoProfile fixed = HumanizerStore::builtinAuto().first();
        fixed.lengthMode = int(NoteLength::Profile);
        plan = chordPlan(c.text, c.timing, true, false, 100, &fixed);
        CHECK(plan.notes[0].automatic.keyHoldMs.isEmpty());
    }
    // Switched off: one length for a chord, its longest key's.
    plan = chordPlan(c.text, c.timing, false);
    CHECK(plan.notes[0].keyDurationMs.isEmpty() && plan.notes[0].automatic.keyHoldMs.isEmpty() && plan.notes[0].automatic.holdMs == 1000);

    // The next note plays one of the chord's keys again: only that key comes up for it.
    const Midi::Conversion again = importNotes({{0, 500, 60}, {0, 700, 64}, {500, 300, 60}});
    CHECK_EQ(again.text, QString("[tu] t"));
    CHECK(storedLengths(again.timing, 0) == (QVector<int>{500, 700}));
    plan = chordPlan(again.text, again.timing);
    const int gap = 500 - plan.notes[0].automatic.holdOf(0, 0);
    CHECK(gap > 0 && gap <= 60 && plan.notes[0].automatic.holdOf(0, 1) == 700);
    const Midi::Conversion shared = importNotes({{0, 700, 64}, {0, 700, 67}, {500, 300, 62}, {600, 100, 64}});   // both as long as each other
    CHECK(storedLengths(shared.timing, 0).isEmpty());
    plan = chordPlan(shared.text, shared.timing);
    CHECK(plan.notes[0].automatic.holdMs == 700 && plan.notes[0].automatic.keyHoldMs.isEmpty());   // y isn't one of them
    const Timing::Plan off = chordPlan(again.text, again.timing, false);
    CHECK(off.notes[0].automatic.keyHoldMs.isEmpty() && off.notes[0].automatic.holdMs < 500);   // as it was: all up before it

    // A sheet saved before: exactly what the option switched off gives, whichever way the option is.
    const QJsonObject older = olderTiming(again.timing);
    for (const bool own : {true, false})
        for (const bool original : {true, false}) {
            const Timing::Plan was = chordPlan(again.text, older, own, original), now = chordPlan(again.text, again.timing, false, original);
            CHECK(was.notes.size() == now.notes.size());
            for (int i = 0; i < was.notes.size() && i < now.notes.size(); ++i)
                CHECK(was.notes[i].keyDurationMs.isEmpty() && was.notes[i].automatic.keyHoldMs.isEmpty() && was.notes[i].automatic.holdMs == now.notes[i].automatic.holdMs
                      && was.notes[i].startMs == now.notes[i].startMs && was.notes[i].durationMs == now.notes[i].durationMs);
        }

    // Out to a MIDI file and in again: the same keys, starts and lengths — and a group's.
    const Midi::Conversion run = importNotes({{0, 900, 60}, {40, 300, 64}, {80, 500, 67}, {1200, 200, 62}}, true);
    CHECK_EQ(run.text, QString("{tuo} y"));
    CHECK(storedLengths(run.timing, 0) == (QVector<int>{900, 300, 500}));
    for (const Midi::Conversion& one : {c, run}) {
        const Notation::Sheet sheet = Notation::parse(one.text);
        Midi::File back;
        QString err;
        CHECK(Midi::parse(Midi::write(sheet, chordPlan(one.text, one.timing), "Chords", 30), &back, &err));
        QVector<MidiNote> got;
        for (const Midi::Note& n : back.notes)
            got.push_back({int(std::llround(back.tickToUs(n.tick) / 1000.0)), int(std::llround((back.tickToUs(n.endTick) - back.tickToUs(n.tick)) / 1000.0)), n.pitch});
        const QVector<MidiNote> all = one.text.startsWith('[') ? notes : QVector<MidiNote>{{0, 900, 60}, {40, 300, 64}, {80, 500, 67}, {1200, 200, 62}};
        CHECK_EQ(int(got.size()), int(all.size()));
        for (const MidiNote& n : all) {
            const bool there = std::any_of(got.cbegin(), got.cend(), [&](const MidiNote& g) { return g.pitch == n.pitch && std::abs(g.at - n.at) <= 2 && std::abs(g.length - n.length) <= 2; });
            CHECK(there);
            if (!there) for (const MidiNote& g : got) std::printf("    FAILINFO wrote %d at %d for %d ms (wanted %d at %d for %d)\n", g.pitch, g.at, g.length, n.pitch, n.at, n.length);
        }
    }

    // Edits: a key's length stays with the key.
    auto timed = [&](const NoteEdit::Result& r) { CHECK(r.ok); return NoteEdit::remapTiming(c.timing, r); };
    {
        const auto r = NoteEdit::replace(c.text, 0, 0, "[to]");   // u taken out
        const QJsonObject t = timed(r);
        CHECK(Timing::sourceFor(t, r.text, 3).valid && storedLengths(t, 0) == (QVector<int>{1000, 600}));
    }
    {
        const auto r = NoteEdit::convert(c.text, 0, 0, NoteEdit::Group::Run);
        const QJsonObject t = timed(r);
        CHECK(r.text.startsWith("{tuo}") && storedLengths(t, 0) == (QVector<int>{1000, 250, 600}));
        const auto back = NoteEdit::convert(r.text, 0, 0, NoteEdit::Group::Chord);
        CHECK(back.ok && storedLengths(NoteEdit::remapTiming(t, back), 0) == (QVector<int>{1000, 250, 600}));
    }
    {
        const auto r = NoteEdit::combine(c.text, 0, {0, 1}, NoteEdit::Group::Chord);
        const QJsonObject t = timed(r);
        const Notation::Sheet s = Notation::parse(r.text);
        CHECK(s.events.size() == 2 && Timing::sourceFor(t, r.text, 2).valid);
        const QString keys = s.events.value(0).steps.value(0).keys;
        const QVector<int> l = storedLengths(t, 0);
        CHECK(keys.size() == 4 && l.size() == 4 && l.value(keys.indexOf('y')) == 300 && l.value(keys.indexOf('u')) == 250 && l.value(keys.indexOf('t')) == 1000);
    }
    {
        const auto r = NoteEdit::split(c.text, 0, 0);
        const QJsonObject t = timed(r);
        CHECK(Timing::sourceFor(t, r.text, int(Notation::parse(r.text).events.size())).valid);
        for (int i = 0; i < 3; ++i) CHECK(storedLengths(t, i).isEmpty());   // notes of one key each
    }
    {
        const auto r = NoteEdit::transposeNotes(c.text, 0, {0}, 2);
        CHECK(storedLengths(timed(r), 0) == (QVector<int>{1000, 250, 600}));
    }
    {
        const auto r = NoteEdit::remove(c.text, 0, {1});   // another note
        CHECK(storedLengths(timed(r), 0) == (QVector<int>{1000, 250, 600}));
    }
}

static void testChordPlaying() {
    section("chords: one press, each key let go at its own time; the option; the viewers; what was played leaves the piano");
    auto& ap = Autoplayer::instance();
    auto& sender = KeySender::instance();
    auto& prefs = Preferences::instance();
    auto& store = SheetStore::instance();
    CHECK(prefs.chordKeyLengths());   // on, unless you switch it off
    sender.simulate = true;
    ap.allowSelfTarget = true;
    ap.stop();
    const bool original = prefs.originalTiming(), holdNote = prefs.holdNote(), keepLength = prefs.holdNoteKeepsLength(), scheduling = prefs.autoScheduling(),
               instant = prefs.instantPress();
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setSpeedPercent(100);
    prefs.setOriginalTiming(true);
    prefs.setAutoScheduling(false);
    prefs.setInstantPress(false);
    QString err;
    const Midi::Conversion c = importNotes({{0, 800, 60}, {0, 200, 64}, {0, 500, 67}, {1000, 300, 62}, {1400, 200, 65}});
    CHECK_EQ(c.text, QString("[tuo] y i"));
    const QString id = store.create("Chord lengths", c.text, &err);
    CHECK(store.setTiming(id, c.timing));
    CHECK(ap.loadSheet(id, &err));
    CHECK(ap.plan().notes.value(0).keyDurationMs == (Lengths{{800, 200, 500}}));

    QHash<QChar, qint64> downAt, upAt;
    const auto a = QObject::connect(&sender, &KeySender::pressedKeys, &ap, [&](const QString& keys, qint64 at) { for (QChar k : keys) downAt.insert(k, at); });
    const auto b = QObject::connect(&sender, &KeySender::releasedKey, &ap, [&](QChar key, qint64 at) { upAt.insert(key, at); });
    auto heldFor = [&](QChar key) { return upAt.contains(key) && downAt.contains(key) ? int(upAt[key] - downAt[key]) : -1; };
    auto play = [&](int ms) {
        downAt.clear();
        upAt.clear();
        sender.sent.clear();
        CHECK(ap.start(&err));
        wait(ms);
        sender.flush();
    };
    auto around = [&](QChar key, int ms) {
        const int got = heldFor(key);
        const bool ok = std::abs(got - ms) <= 45;
        if (!ok) std::printf("    FAILINFO %c was down for %d ms, not about %d\n", key.toLatin1(), got, ms);
        return ok;
    };
    ap.setMode(Autoplayer::Mode::Automatic);
    play(2100);
    CHECK(sender.sent == (QStringList{"tuo", "y", "i"}));   // one press for the chord
    CHECK(around('t', 800) && around('u', 200) && around('o', 500) && around('y', 300) && around('i', 200));
    CHECK_EQ(sender.keysDown(), 0);
    ap.stop();

    // Off: all of them as long as the longest. The sheet stays as it is, and it's kept for next time.
    prefs.setChordKeyLengths(false);
    CHECK(Paths::settings().value("playback/chordKeyLengths").toBool() == false);
    wait(30);
    CHECK(ap.plan().notes.value(0).keyDurationMs.isEmpty());   // at once, with the sheet loaded
    play(1200);
    CHECK(around('t', 800) && around('u', 800) && around('o', 800));
    ap.stop();
    const QJsonObject kept = Config::capture();
    CHECK(kept.contains("chordKeyLengths") && !kept.value("chordKeyLengths").toBool());
    prefs.setChordKeyLengths(true);
    wait(30);
    CHECK(ap.plan().notes.value(0).keyDurationMs == (Lengths{{800, 200, 500}}));
    Config::apply(QJsonObject{{"format", "shhh-config"}, {"version", kept.value("version")}, {"chordKeyLengths", false}});
    CHECK(!prefs.chordKeyLengths());
    prefs.setChordKeyLengths(true);

    // Held with the trigger key: the chord stays until it comes up. With Manual's note length as
    // written, each key at least its own; and not held, each its own there too.
    ap.setMode(Autoplayer::Mode::Manual);
    prefs.setOriginalTiming(false);
    auto& humanizer = HumanizerStore::instance();
    const QString wasManual = humanizer.activeManualId();
    ManualProfile asWritten = HumanizerStore::builtinManual().first();
    asWritten.id.clear();
    asWritten.name = "As written";
    asWritten.lengthMode = int(NoteLength::AsWritten);
    const QString writtenId = humanizer.saveManual(asWritten);
    const quint32 trigger = prefs.keys(Preferences::Action::Trigger).first();
    for (const bool written : {false, true}) {
        humanizer.setActiveManual(written ? writtenId : wasManual);
        prefs.setHoldNote(true);
        ap.seek(0);
        play(60);
        natKeyDown(trigger);
        wait(330);
        sender.flush();
        CHECK(upAt.isEmpty() && downAt.size() == 3);
        natKeyUp(trigger);
        wait(700);
        sender.flush();
        if (written) CHECK(heldFor('u') >= 320 && heldFor('u') < 480 && around('o', 500) && around('t', 800));
        else CHECK(heldFor('u') >= 320 && heldFor('u') < 480 && heldFor('o') == heldFor('u') && heldFor('t') == heldFor('u'));
        ap.stop();
        CHECK_EQ(sender.keysDown(), 0);
        prefs.setHoldNote(false);
        ap.seek(0);
        play(60);
        natKeyDown(trigger);
        natKeyUp(trigger);
        wait(1000);
        sender.flush();
        if (written) CHECK(around('t', 800) && around('u', 200) && around('o', 500));
        else CHECK(heldFor('t') >= 0 && heldFor('t') < 200 && std::abs(heldFor('t') - heldFor('u')) < 20);   // a short press, as Manual's are
        ap.stop();
    }
    humanizer.setActiveManual(wasManual);
    humanizer.removeManual(writtenId);
    prefs.setOriginalTiming(true);
    prefs.setHoldNote(holdNote);
    QObject::disconnect(a);
    QObject::disconnect(b);

    // The viewers: blocks as long as their keys.
    ap.seek(0);
    ViewerStyle vs = ViewerStyle::current();
    const ViewerStyle before = vs;
    vs.pianoMotion = ViewerStyle::Falling;
    vs.save();
    PianoKeyboard piano;
    piano.setFill(true);
    piano.resize(900, 420);
    piano.show();
    wait(60);
    const double tall = piano.noteRect(0, 0, 0).height();
    CHECK(tall > 40 && std::abs(piano.noteRect(0, 0, 1).height() / tall - 200.0 / 800) < 0.05 && std::abs(piano.noteRect(0, 0, 2).height() / tall - 500.0 / 800) < 0.05);
    shootWidget(&piano, "chord_lengths_piano");
    {
        auto& doc = SheetDocument::live();
        NoteWorkspace ws(&doc, false);
        ws.resize(1200, 760);
        ws.show();
        wait(250);
        if (auto* roll = ws.findChild<RollView*>()) {
            roll->setSelection({0}, 0);
            wait(150);
            CHECK_EQ(roll->keyDurationMs(0, 0, 0, 800), 800);
            CHECK_EQ(roll->keyDurationMs(0, 0, 1, 800), 200);
            CHECK_EQ(roll->keyDurationMs(1, 0, 0, 300), 300);
            auto* facts = ws.findChild<QLabel*>("noteFacts");
            CHECK(facts && facts->text().contains("t 800") && facts->text().contains("u 200") && facts->text().contains("o 500"));
        } else CHECK(false);
        shootWidget(&ws, "chord_lengths_notes");
    }

    // What was played leaves the piano when it's over, though in Manual the sheet waits for you:
    // no half notes left above the keys.
    const Midi::Conversion dense = importNotes({{0, 1000, 60}, {0, 1000, 64}, {300, 900, 62}, {600, 200, 65}});
    CHECK_EQ(dense.text, QString("[tu] y i"));
    const QString id2 = store.create("Waits for you", dense.text, &err);
    CHECK(store.setTiming(id2, dense.timing) && ap.loadSheet(id2, &err));
    prefs.setHoldNote(false);
    auto empty = [&](QChar key) {   // nothing in a key's column, down to the keys
        const QImage img = piano.grab().toImage();
        const int x = int(piano.layout().center(Notation::pitchOf(key))), none = int(piano.layout().center(Notation::pitchOf('2')));
        for (int y = 4; y < int(piano.keysRect().top()) - 4; y += 3)
            if (img.pixelColor(x, y) != img.pixelColor(none, y)) return false;
        return true;
    };
    CHECK(ap.start(&err));
    wait(120);
    CHECK(!empty('t') && !empty('y'));
    natKeyDown(trigger);
    natKeyUp(trigger);
    wait(500);
    CHECK(piano.noteRect(0).height() > 4 && !empty('t') && !empty('y'));   // still sounding: still there, and sinking
    const double part = piano.noteRect(0).height();
    wait(200);
    CHECK(piano.noteRect(0).height() < part);
    wait(700);
    CHECK(piano.noteRect(0).height() < 1 && empty('t') && empty('u'));     // over: gone
    CHECK(piano.noteRect(1).height() > 10 && !empty('y'));                  // the next one waits on its key
    shootWidget(&piano, "piano_waiting");
    // Paused in the middle of one, and stopped: nothing is left hanging either.
    natKeyDown(trigger);
    natKeyUp(trigger);
    wait(150);
    ap.pause();
    wait(1100);
    CHECK(empty('y'));
    ap.resume();
    wait(60);
    CHECK(!empty('i'));
    ap.stop();
    wait(1000);
    // Automatic, to the end: the last note goes as well.
    ap.setMode(Autoplayer::Mode::Automatic);
    ap.seek(0);
    CHECK(ap.start(&err));
    wait(2600);
    CHECK(piano.noteRect(2).height() < 1 || ap.position() == 0);
    ap.stop();

    before.save();
    prefs.setHoldNote(holdNote);
    prefs.setHoldNoteKeepsLength(keepLength);
    prefs.setOriginalTiming(original);
    prefs.setAutoScheduling(scheduling);
    prefs.setInstantPress(instant);
    ap.setMode(Autoplayer::Mode::Manual);
    ap.unload();
    store.remove(id);
    store.remove(id2);
    ap.allowSelfTarget = false;
    sender.sent.clear();
}

// Settings › Playback has the option; the command palette finds it.
static void testChordSetting() {
    section("chords: the option in Settings");
    auto& prefs = Preferences::instance();
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1200, 820);
    window.show();
    window.go("settings", false);
    wait(200);
    QList<Toggle*> found = window.findChildren<Toggle*>("chordKeyLengths");
    CHECK_EQ(int(found.size()), 1);   // one place for it
    if (found.isEmpty()) return;
    Toggle* t = found.first();
    emit Bus::instance().revealSetting("chordKeyLengths");   // as the command palette does
    wait(500);
    CHECK(t->isVisible() && window.rect().contains(QRect(t->mapTo(&window, QPoint()), t->size())));
    CHECK(t->isChecked() && prefs.chordKeyLengths());
    t->click();
    CHECK(!t->isChecked() && !prefs.chordKeyLengths());
    prefs.setChordKeyLengths(true);   // from elsewhere (a configuration): shown
    wait(30);
    CHECK(t->isChecked());
    shootWidget(t->window(), "chord_setting");
}

static void testChordLengths() {
    testChordImport();
    testChordPlaying();
    testChordSetting();
}
