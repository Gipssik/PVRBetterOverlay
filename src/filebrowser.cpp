#include "filebrowser.h"

#include <windows.h>

#include <shlobj.h>
#include <shlwapi.h>

#include <algorithm>
#include <iterator>
#include <mutex>
#include <optional>
#include <thread>

namespace pd {

namespace {
// What Windows has (or can get) a codec for.
constexpr const wchar_t* kPictureTypes[] = {L".jpg", L".jpeg", L".jfif", L".png",  L".bmp",  L".gif", L".tif",
                                            L".tiff", L".webp", L".heic", L".heif", L".avif", L".jxr"};

std::wstring knownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &path))) out = path;
    CoTaskMemFree(path);
    return out;
}

std::wstring describe(const WIN32_FIND_DATAW& f) {
    std::wstring out;
    SYSTEMTIME utc{}, local{};
    wchar_t text[64] = {};
    if (FileTimeToSystemTime(&f.ftLastWriteTime, &utc) && SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local) &&
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &local, nullptr, text, 64, nullptr) > 0) {
        out = text;
    }
    const auto size = static_cast<LONGLONG>((static_cast<uint64_t>(f.nFileSizeHigh) << 32) | f.nFileSizeLow);
    if (StrFormatByteSizeW(size, text, 64)) out += (out.empty() ? L"" : L"  ·  ") + std::wstring(text);
    return out;
}

// "C:\" and "\\server\share" have nothing above them.
bool isTop(std::wstring_view folder) {
    if (folder.size() <= 3) return true;
    if (folder.substr(0, 2) != L"\\\\") return false;
    const size_t share = folder.find(L'\\', 2);
    return share == std::wstring_view::npos || folder.find(L'\\', share + 1) == std::wstring_view::npos;
}
}  // namespace

bool isPictureName(std::wstring_view name) {
    const size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring_view::npos) return false;
    const std::wstring ext(name.substr(dot));
    return std::any_of(std::begin(kPictureTypes), std::end(kPictureTypes),
                       [&](const wchar_t* type) { return _wcsicmp(ext.c_str(), type) == 0; });
}

std::wstring joinPath(const std::wstring& folder, const std::wstring& name) {
    return folder.empty() || folder.back() == L'\\' ? folder + name : folder + L"\\" + name;
}

std::wstring parentFolder(const std::wstring& folder) {
    std::wstring_view path = folder;
    if (path.size() > 3 && path.back() == L'\\') path.remove_suffix(1);
    if (isTop(path)) return {};
    const size_t slash = path.find_last_of(L'\\');
    if (slash == std::wstring_view::npos) return {};
    // A drive's top keeps its backslash: "C:" alone means the current folder there.
    return std::wstring(path.substr(0, slash == 2 && path[1] == L':' ? 3 : slash));
}

int placeOf(const std::vector<FilePlace>& places, const std::wstring& folder) {
    int best = -1;
    size_t bestLength = 0;
    for (size_t i = 0; i < places.size(); ++i) {
        const std::wstring& p = places[i].path;
        if (p.size() <= bestLength || folder.size() < p.size() || _wcsnicmp(folder.c_str(), p.c_str(), p.size()) != 0) continue;
        // "C:\Users\me\Desktop2" isn't in "C:\Users\me\Desktop".
        if (folder.size() > p.size() && p.back() != L'\\' && folder[p.size()] != L'\\') continue;
        best = static_cast<int>(i);
        bestLength = p.size();
    }
    return best;
}

FileListing listFolder(const std::wstring& folder) {
    FileListing out;
    out.folder = folder;
    WIN32_FIND_DATAW f{};
    const HANDLE find = FindFirstFileExW(joinPath(folder, L"*").c_str(), FindExInfoBasic, &f, FindExSearchNameMatch, nullptr,
                                         FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE) {
        out.failed = GetLastError() != ERROR_FILE_NOT_FOUND;  // an empty drive has no entries at all
        return out;
    }
    do {
        if ((f.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) || wcscmp(f.cFileName, L".") == 0 || wcscmp(f.cFileName, L"..") == 0) continue;
        const bool isFolder = (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (isFolder) out.entries.push_back({f.cFileName, true, {}});
        else if (isPictureName(f.cFileName)) out.entries.push_back({f.cFileName, false, describe(f)});
    } while (FindNextFileW(find, &f));
    FindClose(find);
    std::sort(out.entries.begin(), out.entries.end(), [](const FileEntry& a, const FileEntry& b) {
        if (a.folder != b.folder) return a.folder;
        return StrCmpLogicalW(a.name.c_str(), b.name.c_str()) < 0;
    });
    return out;
}

std::vector<FilePlace> listPlaces() {
    std::vector<FilePlace> out;
    const auto add = [&](FilePlace::Kind kind, const wchar_t* label, REFKNOWNFOLDERID id) {
        if (std::wstring path = knownFolder(id); !path.empty()) out.push_back({kind, label, std::move(path)});
    };
    add(FilePlace::Kind::Pictures, L"Pictures", FOLDERID_Pictures);
    add(FilePlace::Kind::Desktop, L"Desktop", FOLDERID_Desktop);
    add(FilePlace::Kind::Downloads, L"Downloads", FOLDERID_Downloads);

    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(drives & (1u << i))) continue;
        const std::wstring letter(1, static_cast<wchar_t>(L'A' + i)), root = letter + L":\\";
        const UINT type = GetDriveTypeW(root.c_str());
        if (type == DRIVE_UNKNOWN || type == DRIVE_NO_ROOT_DIR) continue;
        wchar_t name[MAX_PATH + 1] = {};
        // An offline share can take long to answer, and its letter says enough.
        const bool ready = type == DRIVE_REMOTE || GetVolumeInformationW(root.c_str(), name, MAX_PATH + 1, nullptr, nullptr, nullptr, nullptr, 0);
        if (!ready && type != DRIVE_FIXED) continue;  // an empty card reader or disc drive
        const auto kind = type == DRIVE_REMOTE                                ? FilePlace::Kind::Network
                          : type == DRIVE_REMOVABLE || type == DRIVE_CDROM ? FilePlace::Kind::Removable
                                                                           : FilePlace::Kind::Drive;
        out.push_back({kind, name[0] ? letter + L":  " + name : letter + L":", root});
    }
    return out;
}

struct FileBrowser::Shared {
    std::mutex mutex;
    std::optional<FileListing> listing;
    unsigned generation = 0;  // of `listing`
    std::optional<std::vector<FilePlace>> places;
};

FileBrowser::FileBrowser() : m_shared(std::make_shared<Shared>()) {}

void FileBrowser::open(const std::wstring& folder) {
    m_folder = folder;
    m_loading = true;
    std::thread([shared = m_shared, folder, generation = ++m_generation] {
        SetThreadErrorMode(SEM_FAILCRITICALERRORS, nullptr);  // no "insert a disk" window on the desktop
        FileListing listing = listFolder(folder);
        std::lock_guard lock(shared->mutex);
        if (generation < shared->generation) return;  // another folder was opened meanwhile and is read already
        shared->generation = generation;
        shared->listing = std::move(listing);
    }).detach();
}

void FileBrowser::openPictures() {
    std::wstring folder = knownFolder(FOLDERID_Pictures);
    open(folder.empty() ? L"C:\\" : folder);
}

void FileBrowser::refreshPlaces() {
    std::thread([shared = m_shared] {
        SetThreadErrorMode(SEM_FAILCRITICALERRORS, nullptr);
        auto places = listPlaces();
        std::lock_guard lock(shared->mutex);
        shared->places = std::move(places);
    }).detach();
}

bool FileBrowser::poll() {
    std::lock_guard lock(m_shared->mutex);
    if (m_shared->places) {
        m_places = std::move(*m_shared->places);
        m_shared->places.reset();
        ++m_version;
    }
    if (!m_shared->listing) return false;
    const bool wanted = m_shared->generation == m_generation;
    if (wanted) {
        m_listing = std::move(*m_shared->listing);
        m_loading = false;
        ++m_version;
    }
    m_shared->listing.reset();
    return wanted;
}

}  // namespace pd
