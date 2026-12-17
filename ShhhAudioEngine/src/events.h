#pragma once
#include "ShhhAudioEngine/Engine.h"
#include <chrono>
#include <fstream>

namespace ShhhAudioEngine {
// TensorBoard scalar events use the TFRecord framing format and the simple_value
// field of Summary.Value. Only the scalar subset of the protobuf schema is needed.
class Events {
    std::ofstream file;
    static uint32_t checksum(const std::string& bytes) {
        uint32_t crc = ~0u;
        for (unsigned char b : bytes) {
            crc ^= b;
            for (int i = 0; i < 8; ++i)
                crc = (crc >> 1) ^ ((crc & 1) ? 0x82f63b78u : 0);
        }
        crc = ~crc;
        return ((crc >> 15) | (crc << 17)) + 0xa282ead8u;
    }
    template <class T> static std::string fixed(T value) {
        return std::string(reinterpret_cast<const char*>(&value), sizeof(T));
    }
    static std::string varint(uint64_t x) {
        std::string out;
        while (x >= 128) {
            out += char((x & 127) | 128);
            x >>= 7;
        }
        out += char(x);
        return out;
    }
    static std::string field(char tag, const std::string& value) {
        return tag + varint(value.size()) + value;
    }
    void record(int step, const std::string& body) {
        using namespace std::chrono;
        auto time = duration<double>(system_clock::now().time_since_epoch()).count();
        auto event = '\x09' + fixed(time) + '\x10' + varint(step) + body;
        auto len = fixed(uint64_t(event.size()));
        file << len << fixed(checksum(len)) << event << fixed(checksum(event));
        file.flush();
    }

  public:
    explicit Events(Path checkpoint) {
        checkpoint += ".log";
        std::filesystem::create_directories(checkpoint);
        auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
        file.exceptions(std::ios::badbit | std::ios::failbit);
        file.open(checkpoint / ("events.out.tfevents." + std::to_string(stamp) + ".ShhhAudioEngine"),
                  std::ios::binary);
        record(0, field(0x1a, "brain.Event:2"));
    }
    void scalar(int step, const std::string& tag, double value) {
        auto summary = field(0x0a, field(0x0a, tag) + '\x15' + fixed(float(value)));
        record(step, field(0x2a, summary));
    }
};
} // namespace ShhhAudioEngine
