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
    p.showVisualizer = false;
    p.mixRecording = {true, false, 16, "~/takes"};
    p.trackRecording[2] = {false, {true, true, 32, "/x/y"}};
    p.controllerMaps = {{"Some port", "Some map"}};
    CHECK(parseUiPrefs(dumpUiPrefs(p)) == p);
    const UiPrefs odd = parseUiPrefs(R"({"record_mix":{"wav":false,"bits":5},"record_voices":[3,{"loop":false},{"midi":"x"}]})");
    CHECK(odd.mixRecording == UiPrefs{}.mixRecording);
    CHECK(odd.trackRecording == UiPrefs{}.trackRecording);  // Rec must always have something to record into
    for (const char* bad : {"", "{broken", "[]", "7"}) CHECK(parseUiPrefs(bad) == UiPrefs{});
    CHECK(parseUiPrefs(R"({"theme":42,"font_size":"big","buffer_size":300})").bufferSize == 512);
    CHECK_FALSE(parseUiPrefs(R"({"theme":"LIGHT"})").dark);
    CHECK(parseUiPrefs(R"({"font_size":1e300,"window_width":-4})").fontSize == UiPrefs::kFontMax);
}

TEST_CASE("preferences are stored in the config folder") {
    const test::TempDir dir("prefs");
    test::setVariable("SYNTH_CONFIG_DIR", dir.path() / "new");
    CHECK(loadUiPrefs() == UiPrefs{});
    UiPrefs p;
    p.fontSize = 21;
    REQUIRE(saveUiPrefs(p));
    CHECK(loadUiPrefs() == p);
    test::setVariable("SYNTH_CONFIG_DIR", {});
}

TEST_CASE("the program's folders follow XDG") {
    test::setVariable("XDG_DATA_HOME", "/data");
    CHECK(userPresetDir() == "/data/synth/presets");
    test::setVariable("XDG_DATA_HOME", {});
}

TEST_CASE("a path becomes an address") {
    CHECK(fileUrl("/Users/me/Music/My songs/50% #1") == "file:///Users/me/Music/My%20songs/50%25%20%231");
    CHECK(fileUrl(std::filesystem::path("/a/\xC3\xBC")) == "file:///a/%C3%BC");
}

TEST_CASE("files with any letters in their names can be written, read and replaced") {
    const test::TempDir dir("letters");
    const std::filesystem::path path = dir.path() / "Größe 声" / "Café.json";
    REQUIRE(writeTextFile(path, "one"));
    REQUIRE(writeTextFile(path, "two\n"));
    CHECK(readTextFile(path) == "two\n");
    CHECK(path.filename().string() == "Café.json");
    std::FILE* f = openFile(path, "wbx");
    CHECK_FALSE(f);  // it is there already
    f = openFile(path, "rb");
    REQUIRE(f);
    CHECK(seekFile(f, 2));
    CHECK(tellFile(f) == 2);
    CHECK(std::fgetc(f) == 'o');
    // As when a recording is renamed or deleted while it can be played.
    std::error_code ec;
    std::filesystem::rename(path, dir.path() / "b", ec);
    CHECK_FALSE(ec);
    std::filesystem::remove(dir.path() / "b", ec);
    CHECK_FALSE(ec);
    std::fclose(f);
}

#ifdef __APPLE__
TEST_CASE("the user's files are where macOS keeps them") {
    CHECK(configDir() == homeDir() / "Library/Application Support/Synthia");
    CHECK(userPresetDir() == homeDir() / "Library/Application Support/Synthia/presets");
}
#endif

#ifdef _WIN32
TEST_CASE("names that Windows can't store are refused, and the usual folders are found") {
    for (const char* bad : {"a:b", "what?", "a*", "\"x\"", "<", "a|b", "con", "NUL.json", "Com1", "end.", ""}) CHECK_FALSE(storableName(bad));
    for (const char* good : {"Warm pad", "Console", "Com10", "a.b", "Größe"}) CHECK(storableName(good));
    CHECK(userRecordingDir().is_absolute());
    CHECK(configDir().is_absolute());
    CHECK(userPresetDir().filename() == "presets");
}
#endif
