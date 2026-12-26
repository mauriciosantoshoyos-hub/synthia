// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "midi/byte_parser.h"

#include <initializer_list>
#include <random>
#include <vector>

using namespace synth;

namespace {

/// Return every message in `bytes`, each as status, first and second data byte.
std::vector<std::vector<int>> parsed(std::initializer_list<int> bytes) {
    MidiByteParser parser;
    std::vector<std::vector<int>> out;
    for (const int byte : bytes)
        if (const auto e = parser.push(static_cast<uint8_t>(byte))) out.push_back({e->status, e->data1, e->data2});
    return out;
}

using Messages = std::vector<std::vector<int>>;

}  // namespace

TEST_CASE("bytes from a device become messages") {
    CHECK(parsed({0x93, 60, 90, 0x83, 60, 0}) == Messages{{0x93, 60, 90}, {0x83, 60, 0}});
    CHECK(parsed({0xB0, 64, 127, 0xE1, 0, 64}) == Messages{{0xB0, 64, 127}, {0xE1, 0, 64}});
    CHECK(parsed({0xC0, 5, 0xD0, 9, 0xA0, 60, 1}).empty());  // the synth has no use for these
    CHECK(parsed({0x90, 60, 1, 0xC0, 5, 6, 0x90, 61, 1}) == Messages{{0x90, 60, 1}, {0x90, 61, 1}});
}

TEST_CASE("a status byte that repeats may be left out") {
    CHECK(parsed({0x90, 60, 1, 62, 2, 60, 0}) == Messages{{0x90, 60, 1}, {0x90, 62, 2}, {0x90, 60, 0}});
}

TEST_CASE("clock ticks in the middle of a message don't break it") {
    CHECK(parsed({0x90, 0xF8, 60, 0xFE, 1}) == Messages{{0x90, 60, 1}});
}

TEST_CASE("SysEx and bytes that belong to nothing are skipped") {
    CHECK(parsed({1, 2, 3}).empty());
    CHECK(parsed({0xF0, 0x47, 0x7F, 0xF8, 1, 2, 0xF7, 5, 6, 0x90, 60, 1}) == Messages{{0x90, 60, 1}});
    CHECK(parsed({0xF0, 1, 2, 0x90, 60, 1}) == Messages{{0x90, 60, 1}});  // cut off
    CHECK(parsed({0x90, 60, 0xF2, 1, 2, 3, 0x90, 61, 1}) == Messages{{0x90, 61, 1}});
}

TEST_CASE("whatever comes, only sound messages leave the parser") {
    std::mt19937 random(7);
    MidiByteParser parser;
    for (int i = 0; i < 100000; ++i) {
        const auto e = parser.push(static_cast<uint8_t>(random()));
        if (!e) continue;
        REQUIRE(e->status >= 0x80);
        REQUIRE(e->status < 0xF0);
        REQUIRE(e->data1 < 128);
        REQUIRE(e->data2 < 128);
    }
}
