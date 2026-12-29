#pragma once

#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <vector>
#include <core/file_system.h>
#include <picked/documents.h>

namespace picked
{
/// The folders that the user has picked, and beside them all ordinary paths as before.
class PickedFiles : public core::DiskFileSystem
{
public:
    PickedFiles();

    bool exists(const std::filesystem::path & file) override;
    bool isFolder(const std::filesystem::path & path) override;
    model::Result<uint64_t> size(const std::filesystem::path & file) override;
    model::Result<int64_t> modified(const std::filesystem::path & file) override;
    model::Result<std::filesystem::path> realPath(const std::filesystem::path & file) override;
    /// Android lets a program without the permission for all files make only pictures in its folder for pictures.
    std::filesystem::path temporaryName(const std::filesystem::path & file) const override;
    bool replacesInOneStep(const std::filesystem::path & file) const override;
    bool keepsDates(const std::filesystem::path & folder) const override;
    model::Result<void> replace(const std::filesystem::path & from, const std::filesystem::path & to) override;
    model::Result<void> rename(const std::filesystem::path & from, const std::filesystem::path & to) override;
    model::Result<void> remove(const std::filesystem::path & file) override;
    model::Result<void> createFolders(const std::filesystem::path & folder) override;
    model::Result<void> createFolder(const std::filesystem::path & folder) override;
    /// Not supported in a picked folder: Android would delete a file that comes in at the last moment too.
    model::Result<void> removeEmptyFolder(const std::filesystem::path & folder) override;
    model::Result<std::vector<std::filesystem::path>> fileNames(const std::filesystem::path & folder,
        const std::filesystem::path & start = {}) override;
    model::Result<std::vector<std::filesystem::path>> folderNames(const std::filesystem::path & folder,
        const std::filesystem::path & start = {}) override;
    model::Result<std::vector<core::Subfolder>> subfolders(const std::filesystem::path & folder) override;
    model::Result<std::vector<core::ListedFile>> listFiles(const std::filesystem::path & folder) override;
    model::Result<bool> isSameDrive(const std::filesystem::path & file, const std::filesystem::path & folder) override;
    model::Result<uint64_t> freeSpace(const std::filesystem::path & folder) override;
    model::Result<core::FileStamp> copy(const std::filesystem::path & file, const std::filesystem::path & new_file,
        const core::CopyProgress & progress) override;
    /// Originals in a picked folder all stay, because nothing can hold them unchanged until they are deleted.
    std::vector<core::LeftFile> removeCopied(const std::vector<core::VerifiedCopy> & copies) override;
private:
    using Documents = std::shared_ptr<const std::vector<Document>>;
    struct List
    {
        std::chrono::steady_clock::time_point read_at;
        Documents documents;
    };

    /// A list is slow, and the gallery asks for the same one several times in a row.
    model::Result<Documents> list(const std::filesystem::path & folder);
    int openDescriptor(const std::filesystem::path & file, int flags);
    model::Result<void> change(const char * action, const std::filesystem::path & file, const std::function<std::error_code()> & step);
    void forgetLists();

    std::mutex m_mutex;
    std::map<std::filesystem::path, List> m_lists;
    uint64_t m_changes = 0;
};
}
