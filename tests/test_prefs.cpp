// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"
#include "doctest.h"
#include "gui/prefs.h"
#include "helpers.h"

#include <cstdlib>

using namespace synth;

TEST_CASE("font size changes in single points within its limits") {
    CHECK(withFontChange({}, 1).fontSize == 17);
    CHECK(withFontChange({}, -1).fontSize == 15);
    CHECK(withFontChange({}, 99).fontSize == UiPrefs::kFontMax);
    CHECK(withFontChange({}, -99).fontSize == UiPrefs::kFontMin);
}

TEST_CASE("preferences survive saving, and bad files give defaults") {
    UiPrefs p;
    p.dark = false;
    p.fontSize = 22;
    p.audioDevice = "USB \"Audio\"";
    p.bufferSize = 512;
    p.showEffects = false;
    p.mixRecording = {true, false, 16, "~/takes"};
    p.voiceRecording[2] = {false, {true, true, 32, "/x/y"}};
    p.controllerMaps = {{"Some port", "Some map"}};
    CHECK(parseUiPrefs(dumpUiPrefs(p)) == p);
    const UiPrefs odd = parseUiPrefs(R"({"record_mix":{"wav":false,"bits":5},"record_voices":[3,{"loop":false},{"midi":"x"}]})");
    CHECK(odd.mixRecording == UiPrefs{}.mixRecording);
    CHECK(odd.voiceRecording == UiPrefs{}.voiceRecording);  // Rec must always have something to record into
    for (const char* bad : {"", "{broken", "[]", "7"}) CHECK(parseUiPrefs(bad) == UiPrefs{});
    CHECK(parseUiPrefs(R"({"theme":42,"font_size":"big","buffer_size":300})").bufferSize == 512);
    CHECK_FALSE(parseUiPrefs(R"({"theme":"LIGHT"})").dark);
    CHECK(parseUiPrefs(R"({"font_size":1e300,"window_width":-4})").fontSize == UiPrefs::kFontMax);
}

TEST_CASE("preferences are stored in the config folder") {
    const test::TempDir dir("prefs");
    setenv("SYNTH_CONFIG_DIR", (dir.path() / "new").c_str(), 1);
    CHECK(loadUiPrefs() == UiPrefs{});
    UiPrefs p;
    p.fontSize = 21;
    REQUIRE(saveUiPrefs(p));
    CHECK(loadUiPrefs() == p);
    unsetenv("SYNTH_CONFIG_DIR");
}

TEST_CASE("the program's folders follow XDG") {
    setenv("XDG_DATA_HOME", "/data", 1);
    CHECK(userPresetDir() == "/data/synth/presets");
    unsetenv("XDG_DATA_HOME");
}
