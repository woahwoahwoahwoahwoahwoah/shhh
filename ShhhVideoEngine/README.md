# ShhhVideoEngine

C++17 library for detecting notes from piano-roll video pixels and exporting MIDI. No application entry point, GUI, Qt, Python, or background threads managed by the library. Based on the original video2midi project by svsd_val.

## Add to your project

Copy this directory into your project. After defining your target, add these lines to its CMakeLists.txt.

```cmake
add_subdirectory(ShhhVideoEngine)
target_link_libraries(MyApp PRIVATE ShhhVideoEngine::ShhhVideoEngine)
```

The default build uses FFmpeg development headers and libraries for avformat, avcodec, avutil and swscale. Set CMAKE_PREFIX_PATH to your FFmpeg SDK root if necessary. Shared builds need the corresponding runtime libraries.

If your application already decodes video, set `SHHH_WITH_FFMPEG` to `OFF` before add_subdirectory. This leaves only the C++ standard library. You can also compile detector.cpp, settings.cpp and midi.cpp directly and add include/ to your header search path.

## Convert a video file

```cpp
#include <ShhhVideoEngine.h>

void convert(const std::string& video, const std::string& ini) {
    shhh::Settings s;
    s.load(ini); // Existing [options] calibration for this video
    s.notes = shhh::analyze(video, s);
    if (!s.notes.empty())
        shhh::saveMidi(s, shhh::outputPath(s, video));
}
```

Analysis is synchronous. Pass an optional third argument that takes the current frame index and total frame count and returns false to cancel. Cancellation returns an empty vector. The last frame is inclusive, with -1 meaning end of video. Timing uses nominal FPS. Paths are UTF-8. Errors throw standard exceptions. Explicit save paths may overwrite files.

## Feed your own decoded frames

```cpp
#include <ShhhVideoEngine.h>

std::vector<shhh::Note> detectNotes(const std::vector<shhh::FrameView>& frames,
                                    double fps) {
    shhh::Settings s;
    s.count = 61;
    s.base = 36;               // MIDI pitch of the first marker
    s.x = 60; s.y = 673;       // Center of the first white C in pixels
    s.spacing = 24.6;          // Distance between adjacent white keys
    s.blackY = -30;
    s.layout();                // Regenerate markers after geometry changes
    s.colors = {{{166,250,103},0}, {{102,185,207},1}};
    s.tolerance = 30;
    shhh::Tracker tracker(s, fps);
    int index = 0;
    for (auto frame : frames)
        tracker.step(shhh::detect(s, frame), index++);
    return tracker.finish(index);
}
```

Construct a non-owning view with `shhh::FrameView{pixels, width, height, strideBytes, 3}` for RGB or use 4 for RGBA. Provide top-down rows and keep the buffer valid throughout detect(). You can also stream frames one at a time without retaining previous frames. The tracker snapshots the settings at construction. Pass the first frame index after the last processed frame to finish() to release held keys.

Note times and durations use seconds, channels are zero-based, and MIDI pitch is `s.base + note.key`. To export edited notes assign them to `s.notes` and call `shhh::saveMidi(s, "song.mid")`. For separate files set `s.perChannel = true`. Save calibration and notes with `s.save("song.ini")`. GUI-specific settings are ignored. Adjust marker positions and colors for each video. This engine analyzes visible keys, not audio.

## Optional tests

```sh
cmake -S . -B build -DSHHH_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```
