#include <core/file_saver.h>

#include <format>
#include <random>
#include <string_view>
#include <utility>
#include <file_replacing.h>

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
            replaceFile(*m_files, m_temporary, m_target);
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
        if (!files->replacesInOneStep(file))
            tidy(*files, file);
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
