#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <model/file_reader.h>
#include <model/file_writer.h>
#include <model/look_library.h>

namespace rawio
{
/// The looks of the program, and those of the user as files in a folder. The file choices.json in it says which are in use.
class UserLookFiles : public model::LookLibrary
{
public:
    /// The functions must not call this object.
    using Recycle = std::function<model::Result<void>(const std::filesystem::path &)>;

    UserLookFiles(const std::filesystem::path & program_folder, std::filesystem::path user_folder, model::OpenFile open,
        model::SaveFile save, Recycle recycle);
    ~UserLookFiles() override;

    /// One message for each file of the program that was left out.
    const std::vector<std::string> & programProblems() const;

    model::Result<model::SavedLooks> list() override;
    model::Result<model::SavedLook> add(const model::NewLook & look) override;
    model::Result<void> use(const color::ProfileId & id, bool is_used) override;
    model::Result<void> rename(const color::ProfileId & id, const std::string & label) override;
    model::Result<void> remove(const color::ProfileId & id) override;
    model::Result<model::SavedLook> importFile(const std::filesystem::path & file, const std::string & mark = {}) override;
    model::Result<std::filesystem::path> exportFile(const color::ProfileId & id, const std::filesystem::path & folder) override;
    std::optional<color::CameraLookData> find(const color::ProfileId & id) override;
    std::shared_ptr<const color::ProfileStore> store() override;
private:
    struct Content;

    Content read() const;
    std::filesystem::path choicesFile() const;
    void saveChoices(const Content & content) const;
    void createFolder() const;
    template <typename Function>
    auto locked(Function function) -> model::Result<decltype(function())>;

    std::filesystem::path m_folder;
    model::OpenFile m_open;
    model::SaveFile m_save;
    Recycle m_recycle;
    std::unique_ptr<const Content> m_program;
    std::mutex m_mutex;
    std::mutex m_store_mutex;
    std::shared_ptr<const color::ProfileStore> m_store;
};
}
