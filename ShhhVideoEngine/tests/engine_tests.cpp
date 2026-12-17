#include <ShhhVideoEngine.h>
#include <filesystem>
#include <fstream>
#include <iostream>
using namespace shhh;
using namespace std;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x))                                                                                            \
            throw runtime_error(#x);                                                                         \
    } while (false)
static string bytes(string path) {
    ifstream f(filesystem::u8path(path), ios::binary);
    return string(istreambuf_iterator<char>(f), {});
}
static void preferences(string root, string temp) {
    Settings s;
    CHECK(s.x == 60);
    s.load(root + "/tests/spin.mp4.ini");
    CHECK(s.x == 99 && s.colors.size() == 14);
    s.extendPalette(22);
    CHECK(s.colors.size() == 22 && s.colors.back().program == 0);
    s.octave = 2;
    s.base = 24;
    s.track = "Test = résumé";
    s.notes = {{3, 1, .25, .75, 81}};
    s.save(temp + "/test.ini");
    Settings t;
    t.load(temp + "/test.ini");
    CHECK(t.octave == 2 && t.track == s.track && t.base == 24 && t.notes.front().volume == 81);
    CHECK(t.keys.size() == s.keys.size() && t.keys[1].x == s.keys[1].x && t.colors.size() == 22);
    t.refWidth = 640;
    t.refHeight = 480;
    t.adapt({1280, 960});
    CHECK(t.x == 198 && t.keys[1].x == 40 && t.keys[1].y == -92);
    t.load(root + "/tests/legacy.ini");
    CHECK(t.overlap && t.tolerance == 30);
}
static void detection() {
    Settings s;
    s.count = 3;
    s.spacing = 10;
    s.blackY = 0;
    s.x = 1;
    s.y = 4;
    s.layout();
    vector<uint8_t> pixels(100 * 8);
    FrameView image{pixels.data(), 32, 8, 100};
    auto set = [&](Point p, Color c) {
        auto i = p.y * 100 + p.x * 3;
        pixels[i] = c.r;
        pixels[i + 1] = c.g;
        pixels[i + 2] = c.b;
    };
    set(s.point(0), s.colors[0].color);
    set(s.point(1), s.colors[2].color);
    CHECK(detect(s, image) == vector<int>({0, 1, -1}));
    s.roll = true;
    CHECK(detect(s, image) == vector<int>({-1, 1, -1}));
    s.preferWhite = true;
    CHECK(detect(s, image) == vector<int>({0, -1, -1}));
    s.roll = false;
    s.hsv = true;
    s.sparks = true;
    s.sparkY = -2;
    CHECK(detect(s, image)[0] == -1);
    set({1, 2}, {255, 255, 255});
    CHECK(detect(s, image)[0] == 0);
    s.sparks = false;
    s.hsv = false;
    s.perColor = true;
    s.colors[0].tolerance = 1;
    set({1, 4}, {165, 250, 103});
    CHECK(detect(s, image)[0] == -1);
    s.alternate = true;
    s.split = 0;
    CHECK(detect(s, image)[0] == 1);
    s.keyTolerance[0] = 100;
    CHECK(detect(s, image)[0] == -1);
    s.overlap = true;
    Tracker t(s, 10);
    t.step({2, 1, -1}, 4);
    t.step({3, 1, -1}, 5);
    t.step({3, -1, -1}, 6);
    auto notes = t.finish(7);
    CHECK(notes.size() == 3 && notes[0].channel == 2 && notes[1].duration == .2 && notes[2].channel == 3);
    CHECK(splitNote(notes, 2, .6) && notes.size() == 4 && !splitNote(notes, 2, .5));
    s.ignoreShort = true;
    s.minDuration = .2;
    Tracker shortNote(s, 10);
    shortNote.step({1, -1, -1}, 0);
    CHECK(shortNote.finish(1).empty());
    s.snap = true;
    s.ignoreShort = false;
    Tracker snapped(s, 10);
    snapped.step({0, -1, -1}, 0);
    CHECK(snapped.finish(1).front().start == 1);
}

int main(int argc, char **argv) {
    try {
        CHECK(argc == 2);
        preferences(argv[1], ".");
        detection();
        Settings s;
        s.count = 2;
        s.spacing = 50;
        s.x = 10;
        s.y = 10;
        s.blackY = 0;
        s.layout();
        s.colors[0].color = {255, 255, 255};
        s.colors[0].program = 12;
        s.tolerance = 10;
        s.notes = {{0, 0, .1, .3, 100}};
#ifdef SHHH_WITH_FFMPEG
        string path = "piano sample.y4m";
        ofstream f(path, ios::binary);
        f << "YUV4MPEG2 W64 H32 F10:1 Ip A1:1 C420jpeg\n";
        for (int i = 0; i < 4; ++i) {
            f << "FRAME\n";
            string luma(2048, 16);
            if (i)
                for (int y = 5; y < 15; ++y)
                    luma.replace(y * 64 + 5, 10, 10, char(235));
            f << luma << string(1024, char(128));
        }
        f.close();
        Video video(path);
        CHECK(video.frames() == 4 && video.fps() == 10);
        CHECK(video.read(3).view().pixelColor({10, 10}).r > 250);
        CHECK(video.read(0).view().pixelColor({10, 10}).r < 5);
        s.notes = analyze(path, s);
        CHECK(s.notes.size() == 1 && s.notes[0].start == .1 && s.notes[0].duration == .3);
        CHECK(analyze(path, s, [](int, int) { return false; }).empty());
#endif
        saveMidi(s, "test.mid");
        auto data = bytes("test.mid");
        CHECK(data.substr(0, 4) == "MThd");
        CHECK(data.find(string("\0\xc0\x0c\x81\x40\x90\x24\x64\x84\x40\x80\x24\0\0\xff\x2f\0", 17)) !=
              string::npos);
        s.notes.push_back({1, 2, .11, .1, 60});
        s.perChannel = true;
        s.format = 1;
        s.sync = true;
        auto files = saveMidi(s, "test.mid");
        CHECK(files.size() == 2);
        CHECK(bytes(files[1]).find("\x81\x40\x92\x25\x3c") != string::npos);
    } catch (const exception &e) {
        cerr << e.what() << endl;
        return 1;
    }
}
