// Pimax Play's capture settings: normalizing, PimaxToolkit's command line, spotting Play's captures, and
// editing Play's config.json in place.

#include <cstdio>
#include <string>

#include "capturesettings.h"

using namespace pd;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static void testNormalize() {
    CHECK(normalizeResolution(L"auto") == L"auto");
    CHECK(normalizeResolution(L"1440P") == L"1440p");
    CHECK(normalizeResolution(L"4K") == L"2160p");
    CHECK(normalizeResolution(L"4K (2160P)") == L"2160p");
    CHECK(!normalizeResolution(L"8K"));
    CHECK(normalizeAspect(L"16:9") == L"16:9");
    CHECK(!normalizeAspect(L"4:3"));
    CHECK(normalizeEye(L"both") == L"both");
    CHECK(!normalizeEye(L"RIGHT"));
    CHECK(normalizeFps(L"30FPS") == 30);
    CHECK(normalizeFps(L"60") == 60);
    CHECK(!normalizeFps(L"90"));
    CHECK(clampBitrate(2) == 5);
    CHECK(clampBitrate(80) == 50);
    CHECK(clampBitrate(19.6) == 20);
    CHECK(videoSize(L"2160p").width == 3840 && videoSize(L"2160p").height == 2160);
    CHECK(videoSize(L"auto").width == 0);
}

static void testRecordArguments() {
    CaptureSettings s;  // Play's defaults: native size, original aspect, right eye, 60 fps, 20 Mbps, mic on
    CHECK(recordArguments(s, L"C:\\Videos\\PimaxEVO\\Recordings\\", false) ==
          L"record undistorted --output-dir \"C:\\Videos\\PimaxEVO\\Recordings\" --eye right --video-aspect original "
          L"--fps 60 --bitrate 20000k --json-status --no-analytics");

    s.resolution = L"2160p";
    s.aspect = L"16:9";
    s.eye = L"both";
    s.fps = 30;
    s.bitrateMbps = 50;
    s.mic = false;
    s.watermark = true;
    CHECK(recordArguments(s, L"D:\\Rec", false) ==
          L"record undistorted --output-dir \"D:\\Rec\" --eye both --video-aspect 16:9 --fps 30 --bitrate 50000k "
          L"--width 3840 --height 2160 --no-mic --watermark 1 --json-status --no-analytics");
    // Test recordings: no audio at all.
    CHECK(recordArguments(CaptureSettings{}, L"D:\\Rec", true).find(L"--no-audio --no-mic") != std::wstring::npos);
}

static void testCaptureCommands() {
    const std::wstring exe = L"\"C:\\Program Files\\Pimax\\Runtime\\PimaxToolkit.exe\" ";
    CHECK(isMirrorCaptureCommand(exe + L"record undistorted --output-dir \"C:\\x y\" --json-status"));
    CHECK(isMirrorCaptureCommand(exe + L"replay undistorted --duration 60"));
    CHECK(isMirrorCaptureCommand(exe + L"mirror undistorted C:\\temp 1"));
    CHECK(isMirrorCaptureCommand(exe + L"screenshot --view right"));
    CHECK(!isMirrorCaptureCommand(exe + L"record stop"));
    CHECK(!isMirrorCaptureCommand(exe + L"replay save"));
    CHECK(!isMirrorCaptureCommand(exe + L"stream undistorted"));
    CHECK(!isMirrorCaptureCommand(exe + L"osc"));
    CHECK(!isMirrorCaptureCommand(exe));
    CHECK(isMirrorCaptureCommand(L"PimaxToolkit.exe RECORD undistorted"));
}

static void testSetJsonValue() {
    // Like electron-store writes it (tabs): only the value changes.
    std::string json = "{\n\t\"language\": \"en-us\",\n\t\"videoRes\": \"auto\",\n\t\"nested\": {\"videoRes\": 1},\n"
                       "\t\"videoRecordBitrate\": 20,\n\t\"videoIncludeMicAudio\": false\n}";
    CHECK(setJsonValue(json, "videoRes", "\"2160p\""));
    CHECK(setJsonValue(json, "videoRecordBitrate", "35"));
    CHECK(setJsonValue(json, "videoIncludeMicAudio", "true"));
    CHECK(json == "{\n\t\"language\": \"en-us\",\n\t\"videoRes\": \"2160p\",\n\t\"nested\": {\"videoRes\": 1},\n"
                  "\t\"videoRecordBitrate\": 35,\n\t\"videoIncludeMicAudio\": true\n}");

    // A key that isn't there yet goes last, indented like the others.
    CHECK(setJsonValue(json, "videoAspect", "\"16:9\""));
    CHECK(json.ends_with("\t\"videoIncludeMicAudio\": true,\n\t\"videoAspect\": \"16:9\"\n}"));

    // Keys inside nested objects and strings that look like keys are left alone.
    std::string tricky = "{\"a\": \"\\\"videoRes\\\": x\", \"b\": [1, {\"videoRes\": 2}], \"videoRes\": \"1080p\"}";
    CHECK(setJsonValue(tricky, "videoRes", "\"auto\""));
    CHECK(tricky == "{\"a\": \"\\\"videoRes\\\": x\", \"b\": [1, {\"videoRes\": 2}], \"videoRes\": \"auto\"}");

    std::string empty = "{}";
    CHECK(setJsonValue(empty, "k", "1"));
    CHECK(empty == "{\"k\": 1}");

    std::string bom = "\xEF\xBB\xBF{\"k\": 1}";
    CHECK(setJsonValue(bom, "k", "2"));
    CHECK(bom == "\xEF\xBB\xBF{\"k\": 2}");

    std::string notObject = "[1, 2]";
    CHECK(!setJsonValue(notObject, "k", "1"));
    std::string broken = "{\"k\": ";
    CHECK(!setJsonValue(broken, "k", "1"));
}

static void testJsonString() {
    CHECK(jsonString(L"C:\\Videos") == "\"C:\\\\Videos\"");
    CHECK(jsonString(L"say \"hi\"\n") == "\"say \\\"hi\\\"\\n\"" || jsonString(L"say \"hi\"\n") == "\"say \\\"hi\\\"\\u000a\"");
    CHECK(jsonString(L"\u00E9") == "\"\xC3\xA9\"");
    CHECK(jsonString(L"\U0001F600") == "\"\xF0\x9F\x98\x80\"");
}

int main() {
    testNormalize();
    testRecordArguments();
    testCaptureCommands();
    testSetJsonValue();
    testJsonString();
    if (g_failures) {
        std::printf("%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("capture_test: all passed\n");
    return 0;
}
