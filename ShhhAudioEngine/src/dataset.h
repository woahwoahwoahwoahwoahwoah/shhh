#pragma once
#include "ShhhAudioEngine/Engine.h"

namespace ShhhAudioEngine {
struct Recording {
    Path path;
    double duration;
    Notes notes;
};
std::vector<Recording> readDataset(const Path& root, const Path& metadata);
Notes sliceNotes(const Recording&, double begin, double length);
} // namespace ShhhAudioEngine
