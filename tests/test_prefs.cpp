// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "gui/prefs.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

using synth::UiPrefs;

TEST_CASE("ui prefs defaults and clamp") {
    UiPrefs p;
    CHECK(p.fontSize == UiPrefs::kFontDefault);
    CHECK(p.dark);
    CHECK_FALSE(p.setFontSize(16));
    CHECK(p.setFontSize(7));
    CHECK(p.fontSize == UiPrefs::kFontMin);
    CHECK(p.setFontSize(99));
    CHECK(p.fontSize == UiPrefs::kFontMax);
}

TEST_CASE("ui prefs bump and reset") {
    UiPrefs p;
    CHECK(p.bumpFont(1));
    CHECK(p.fontSize == 17);
    CHECK(p.bumpFont(-1));
    CHECK(p.fontSize == 16);
    p.fontSize = UiPrefs::kFontMin;
    CHECK_FALSE(p.bumpFont(-1));
    CHECK(p.fontSize == UiPrefs::kFontMin);
    p.fontSize = UiPrefs::kFontMax;
    CHECK_FALSE(p.bumpFont(1));
    CHECK(p.fontSize == UiPrefs::kFontMax);
    CHECK(p.resetFont());
    CHECK(p.fontSize == UiPrefs::kFontDefault);
    CHECK_FALSE(p.resetFont());
}

TEST_CASE("ui prefs parse") {
    auto p = synth::parseUiPrefs(R"({"theme":"light","font_size":20})");
    CHECK_FALSE(p.dark);
    CHECK(p.fontSize == 20);
    p = synth::parseUiPrefs(R"({"theme":"LIGHT","font_size":8})");
    CHECK_FALSE(p.dark);
    CHECK(p.fontSize == 8);
    p = synth::parseUiPrefs("{not json");
    CHECK(p.dark);
    CHECK(p.fontSize == 16);
    p = synth::parseUiPrefs("");
    CHECK(p.dark);
    CHECK(p.fontSize == 16);
    p = synth::parseUiPrefs(R"({"theme":"dark","font_size":0})");
    CHECK(p.dark);
    CHECK(p.fontSize == 8);
    p = synth::parseUiPrefs(R"({"theme":42,"font_size":"big"})");
    CHECK(p.dark);
    CHECK(p.fontSize == 16);
}

TEST_CASE("ui prefs dump round-trip") {
    UiPrefs p;
    p.dark = false;
    p.fontSize = 22;
    auto q = synth::parseUiPrefs(synth::dumpUiPrefs(p));
    CHECK_FALSE(q.dark);
    CHECK(q.fontSize == 22);
}

TEST_CASE("ui prefs file round-trip and malformed") {
    auto dir = std::filesystem::temp_directory_path() / "synth-ui-prefs-test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    setenv("SYNTH_CONFIG_DIR", dir.c_str(), 1);

    UiPrefs p;
    p.dark = false;
    p.fontSize = 21;
    REQUIRE(synth::saveUiPrefs(p));
    auto q = synth::loadUiPrefs();
    CHECK_FALSE(q.dark);
    CHECK(q.fontSize == 21);

    {
        std::ofstream out(dir / "ui.json", std::ios::trunc);
        out << "{broken";
    }
    q = synth::loadUiPrefs();
    CHECK(q.dark);
    CHECK(q.fontSize == 16);

    std::filesystem::remove(dir / "ui.json");
    q = synth::loadUiPrefs();
    CHECK(q.dark);
    CHECK(q.fontSize == 16);

    unsetenv("SYNTH_CONFIG_DIR");
    std::filesystem::remove_all(dir);
}
