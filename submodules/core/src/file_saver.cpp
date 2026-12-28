#include <core/file_saver.h>

#include <format>
#include <random>
#include <string_view>
#include <utility>

namespace fs = std::filesystem;

namespace core
{
namespace
{
std::string_view toText(std::span<const std::byte> data)
{
    return {reinterpret_cast<const char *>(data.data()), data.size()};
}

fs::path temporaryName(fs::path file)
{
    std::random_device random;
    return file += std::format(".{:08x}{:08x}.tmp", random(), random());
}

/// Always the same, so that the next run of the program finds it.
fs::path nameOfOld(fs::path file)
{
    return file += ".pixellight-old";
}

/// After a crash in replaceInSteps().
void repair(FileSystem & files, const fs::path & file)
{
    const fs::path old = nameOfOld(file);
    if (files.exists(old))
        static_cast<void>(files.exists(file) ? files.remove(old) : files.rename(old, file));
}

/// A crash leaves the old or the new file, but perhaps the old one under its other name.
model::Result<void> replaceInSteps(FileSystem & files, const fs::path & from, const fs::path & to)
{
    if (files.isFolder(to))
        return std::unexpected(model::Error{model::ErrorCode::AccessDenied, toUtf8(to) + " is a folder"});
    const fs::path old = nameOfOld(to);
    const auto moved = files.rename(to, old);
    if (!moved && moved.error().code != model::ErrorCode::NotFound)
        return moved;
    const auto named = files.rename(from, to);
    if (moved)
        static_cast<void>(named ? files.remove(old) : files.rename(old, to));
    return named;
}

class SafeFile : public model::FileWriter
{
public:
    SafeFile(std::shared_ptr<FileSystem> files, fs::path target, fs::path temporary, std::unique_ptr<NewFile> file,
        model::ExistingFile existing) :
        m_files(std::move(files)), m_target(std::move(target)), m_temporary(std::move(temporary)), m_file(std::move(file)),
        m_existing(existing)
    {
    }
    ~SafeFile() override
    {
        m_file.reset();
        if (!m_has_name)
            static_cast<void>(m_files->remove(m_temporary));
    }

    model::Result<void> append(std::span<const std::byte> data) override
    {
        return m_file->append(toText(data));
    }
    model::Result<void> rewriteStart(std::span<const std::byte> data) override
    {
        return m_file->rewriteStart(toText(data));
    }
    model::Result<void> finish() override
    {
        if (auto finished = m_file->finish({}); !finished)
            return finished;
        m_file.reset();
        auto named = m_existing == model::ExistingFile::Keep ? m_files->rename(m_temporary, m_target) :
            m_files->replacesInOneStep() ? m_files->replace(m_temporary, m_target) : replaceInSteps(*m_files, m_temporary, m_target);
        m_has_name = named.has_value();
        return named;
    }
private:
    std::shared_ptr<FileSystem> m_files;
    fs::path m_target;
    fs::path m_temporary;
    std::unique_ptr<NewFile> m_file; /// closed before it gets its name
    model::ExistingFile m_existing;
    bool m_has_name = false;
};
}

model::SaveFile saver(std::shared_ptr<FileSystem> files)
{
    return [files = std::move(files)](const fs::path & file, model::ExistingFile existing) -> model::Result<std::unique_ptr<model::FileWriter>> {
        if (!files->replacesInOneStep())
            repair(*files, file);
        if (existing == model::ExistingFile::Keep && files->exists(file))
            return std::unexpected(model::Error{model::ErrorCode::AlreadyExists, toUtf8(file) + " exists already"});
        fs::path temporary = temporaryName(file);
        auto created = files->createFile(temporary);
        if (!created)
            return std::unexpected(created.error());
        return std::make_unique<SafeFile>(files, file, std::move(temporary), std::move(*created), existing);
    };
}
}
