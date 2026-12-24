#include "import_previews.h"

#include <atomic>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <utility>
#include "core/picture_tools.h"
#include "exceptions.h"
#include "file_names.h"
#include "source_thread.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
const int32_t LONGEST_SIDE = 320;
const int QUALITY = 90;

model::Error silent()
{
    return {model::ErrorCode::Disconnected, "the source does not answer any more"};
}

/// The files of a source can only be read after it has listed them. The list ends with the last wanted one.
model::Result<std::vector<std::optional<SourceFile>>> findFiles(ImportSource & source, const std::vector<fs::path> & wanted,
    std::atomic<size_t> & progress)
{
    std::multimap<fs::path::string_type, size_t> missing;
    for (size_t i = 0; i < wanted.size(); ++i)
        missing.emplace(nameKey(wanted[i].lexically_normal()), i);
    std::vector<std::optional<SourceFile>> found(wanted.size());
    const auto listed = source.list([&](const SourceFile & file) {
        ++progress;
        const auto [first, last] = missing.equal_range(nameKey(file.path.lexically_normal()));
        for (auto it = first; it != last; ++it)
            found[it->second] = file;
        missing.erase(first, last);
        return !missing.empty();
    });
    if (!listed && !missing.empty())
        return std::unexpected(listed.error());
    return found;
}

model::Result<ImportPreview::Jpeg> readPreview(ImportSource & source, const std::optional<SourceFile> & file, model::ImageWriter & writer)
{
    if (!file)
        return std::unexpected(model::Error{model::ErrorCode::NotFound, "this file is not on the source"});
    return withoutExceptions([&] {
        return source.readThumbnail(*file).and_then([&](model::StoredThumbnail && stored) {
            const model::Image image = upright(reduced(withoutBars(std::move(stored.image)), LONGEST_SIDE), stored.orientation);
            return writer.encodeJpeg(image, {QUALITY}).transform([&](std::vector<std::byte> && data) {
                return ImportPreview::Jpeg{image.size, std::move(data)};
            });
        });
    }).transform_error([](const model::Error & problem) {
        return problem.code == model::ErrorCode::Disconnected ? problem :
            model::Error{problem.code, std::format("there is no preview of this file: {}", problem.message)};
    });
}

model::Result<std::vector<ImportPreview>> readPreviews(ImportSource & source, const std::vector<fs::path> & wanted,
    model::ImageWriter & writer, std::atomic<size_t> & progress)
{
    const auto found = findFiles(source, wanted, progress);
    if (!found)
        return std::unexpected(found.error());
    std::vector<ImportPreview> previews;
    for (size_t i = 0; i < wanted.size(); ++i)
    {
        previews.push_back({wanted[i], readPreview(source, (*found)[i], writer)});
        ++progress;
        if (const auto & jpeg = previews.back().jpeg; !jpeg && (jpeg.error().code == model::ErrorCode::Disconnected ||
            jpeg.error().code == model::ErrorCode::Cancelled))
            return std::unexpected(jpeg.error());
    }
    return previews;
}
}

void readImportPreviews(Workspace & workspace, std::shared_ptr<ImportSource> source, std::vector<fs::path> files,
    std::function<void(model::Result<std::vector<ImportPreview>>)> done, std::chrono::milliseconds longest_silence)
{
    using Previews = model::Result<std::vector<ImportPreview>>;
    const auto is_answered = std::make_shared<bool>(false);
    const auto finish = workspace.onMainThread<Previews>([done = std::move(done), is_answered](Previews previews) {
        if (!std::exchange(*is_answered, true))
            done(std::move(previews));
    });
    const auto progress = std::make_shared<std::atomic<size_t>>(0);
    startSourceWork(workspace.services(), {.source = source, .stop = std::make_shared<std::atomic<bool>>(false),
        .work = [source, files = std::move(files), writer = workspace.services().writer, progress, finish] {
            finish(withoutExceptions([&] { return readPreviews(*source, files, *writer, *progress); })
                .transform_error([](const model::Error & problem) {
                    return problem.code == model::ErrorCode::Cancelled ? silent() : problem;
                }));
        }, .give_up = [finish] { finish(std::unexpected(silent())); }, .progress = progress, .longest_silence = longest_silence});
}
}
