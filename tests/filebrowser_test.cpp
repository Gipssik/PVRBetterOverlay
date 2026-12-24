#include <windows.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

#include "filebrowser.h"

using namespace pd;
namespace fs = std::filesystem;

static int g_failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                              \
        }                                                              \
    } while (0)

static void recognizesPictures() {
    CHECK(isPictureName(L"a.jpg"));
    CHECK(isPictureName(L"Sky.Panorama.PNG"));
    CHECK(isPictureName(L"x.webp"));
    CHECK(!isPictureName(L"notes.txt"));
    CHECK(!isPictureName(L"jpg"));
    CHECK(!isPictureName(L"a.jpg.exe"));
    CHECK(!isPictureName(L""));
}

static void goesUp() {
    CHECK(parentFolder(L"C:\\Users\\me") == L"C:\\Users");
    CHECK(parentFolder(L"C:\\Users\\") == L"C:\\");
    CHECK(parentFolder(L"C:\\Users") == L"C:\\");
    CHECK(parentFolder(L"C:\\").empty());
    CHECK(parentFolder(L"\\\\nas\\photos\\2026") == L"\\\\nas\\photos");
    CHECK(parentFolder(L"\\\\nas\\photos").empty());
    CHECK(parentFolder(L"\\\\nas\\photos\\").empty());
    CHECK(parentFolder(L"").empty());
    CHECK(joinPath(L"C:\\", L"Users") == L"C:\\Users");
    CHECK(joinPath(L"C:\\Users", L"me") == L"C:\\Users\\me");
}

static void findsThePlace() {
    const std::vector<FilePlace> places = {{FilePlace::Kind::Desktop, L"Desktop", L"C:\\Users\\me\\Desktop"},
                                           {FilePlace::Kind::Drive, L"C:", L"C:\\"},
                                           {FilePlace::Kind::Drive, L"D:", L"D:\\"}};
    CHECK(placeOf(places, L"C:\\Users\\me\\Desktop") == 0);
    CHECK(placeOf(places, L"c:\\users\\me\\desktop\\Trip") == 0);
    CHECK(placeOf(places, L"C:\\Users\\me\\Desktop2") == 1);
    CHECK(placeOf(places, L"D:\\") == 2);
    CHECK(placeOf(places, L"E:\\x") == -1);
    CHECK(placeOf(places, L"") == -1);
}

static void listsAFolder(const fs::path& dir) {
    for (const wchar_t* name : {L"b", L"A", L"hidden"}) fs::create_directory(dir / name);
    for (const wchar_t* name : {L"img10.jpg", L"img2.jpg", L"IMG1.PNG", L"notes.txt", L"secret.jpg"}) std::ofstream(dir / name) << "x";
    SetFileAttributesW((dir / L"hidden").c_str(), FILE_ATTRIBUTE_HIDDEN);
    SetFileAttributesW((dir / L"secret.jpg").c_str(), FILE_ATTRIBUTE_HIDDEN);

    const FileListing l = listFolder(dir.wstring());
    CHECK(!l.failed);
    const wchar_t* expected[] = {L"A", L"b", L"IMG1.PNG", L"img2.jpg", L"img10.jpg"};
    CHECK(l.entries.size() == 5);
    for (size_t i = 0; i < l.entries.size() && i < 5; ++i) {
        CHECK(l.entries[i].name == expected[i]);
        CHECK(l.entries[i].folder == (i < 2));
        CHECK(l.entries[i].detail.empty() == (i < 2));
    }
    const FileListing empty = listFolder((dir / L"b").wstring());
    CHECK(!empty.failed && empty.entries.empty());
    CHECK(listFolder((dir / L"missing").wstring()).failed);
}

static bool waitFor(FileBrowser& b) {
    for (int i = 0; i < 500; ++i) {
        if (b.poll()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

static void browsesInTheBackground(const fs::path& dir) {
    FileBrowser b;
    b.open(dir.wstring());
    CHECK(b.loading());
    CHECK(waitFor(b) && !b.loading() && b.listing().folder == dir.wstring());
    const uint64_t version = b.version();
    // Two in a row: only the last one counts, whichever is read first.
    b.open(dir.wstring());
    b.open((dir / L"b").wstring());
    CHECK(waitFor(b) && b.listing().folder == (dir / L"b").wstring());
    CHECK(b.version() != version);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(!b.poll() && b.listing().folder == b.folder());
}

int main() {
    recognizesPictures();
    goesUp();
    findsThePlace();
    const fs::path dir = fs::temp_directory_path() / (L"pvrbo_filebrowser_test_" + std::to_wstring(GetCurrentProcessId()));
    fs::create_directories(dir);
    listsAFolder(dir);
    browsesInTheBackground(dir);
    std::error_code ignored;
    fs::remove_all(dir, ignored);
    if (g_failures == 0) std::printf("filebrowser_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
