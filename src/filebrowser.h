#pragma once

// Folders and pictures for the overlay's own file picker (pickerpanel.h). Reading a folder can take long (a
// sleeping disk, a network drive), so it happens on worker threads; the render thread only picks up the result.

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pd {

struct FileEntry {
    std::wstring name;
    bool folder = false;
    std::wstring detail;  // pictures: when it was changed and its size, as Windows writes them
};

struct FileListing {
    std::wstring folder;
    std::vector<FileEntry> entries;  // folders first, sorted like Explorer
    bool failed = false;             // it couldn't be read
};

struct FilePlace {
    enum class Kind { Pictures, Desktop, Downloads, Drive, Removable, Network };
    Kind kind = Kind::Drive;
    std::wstring label, path;
};

bool isPictureName(std::wstring_view name);
std::wstring joinPath(const std::wstring& folder, const std::wstring& name);
// The folder above; empty at the top of a drive or a network share.
std::wstring parentFolder(const std::wstring& folder);
// The place a folder is in (the closest one), or -1.
int placeOf(const std::vector<FilePlace>& places, const std::wstring& folder);

// These read the disk: worker threads only.
FileListing listFolder(const std::wstring& folder);
std::vector<FilePlace> listPlaces();

class FileBrowser {
public:
    FileBrowser();

    void open(const std::wstring& folder);  // the list stays until the new one is read
    void openPictures();                    // the user's Pictures folder
    void refreshPlaces();                   // drives come and go

    // Once per frame while the picker shows. True when a new folder's list came in.
    bool poll();

    const FileListing& listing() const { return m_listing; }
    const std::vector<FilePlace>& places() const { return m_places; }
    const std::wstring& folder() const { return m_folder; }  // the one opened last, read or not
    bool loading() const { return m_loading; }
    uint64_t version() const { return m_version; }  // changes with the listing and the places

private:
    struct Shared;  // outlives this object while a disk is slow
    std::shared_ptr<Shared> m_shared;
    FileListing m_listing;
    std::vector<FilePlace> m_places;
    std::wstring m_folder;
    bool m_loading = false;
    unsigned m_generation = 0;
    uint64_t m_version = 0;
};

}  // namespace pd
