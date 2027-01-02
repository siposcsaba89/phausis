#include "logic/import_messages.h"

#include <algorithm>
#include <set>
#include <utility>
#include <core/file_system.h>
#include <core/jpeg_pairs.h>
#include "logic/file_messages.h"
#include "logic/folder_tree.h"
#include "logic/log_error.h"
#include "logic/messages.h"
#include "logic/photo_listing.h"

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
std::string_view reasonOf(model::ErrorCode code)
{
    switch (code)
    {
    case model::ErrorCode::Disconnected: return "error.disconnected";
    case model::ErrorCode::Busy: return "error.camera_busy";
    case model::ErrorCode::AccessDenied: return "error.no_permission";
    case model::ErrorCode::NotFound: return "error.folder_not_found";
    case model::ErrorCode::Corrupt: return "error.corrupt";
    case model::ErrorCode::Unsupported: return "error.folder_is_link";
    default: return "error.unknown";
    }
}

/// In a few words, for a list.
std::string_view shortReasonOf(model::ErrorCode code)
{
    switch (code)
    {
    case model::ErrorCode::Disconnected: return "import.no_answer";
    case model::ErrorCode::Busy: return "import.is_busy";
    case model::ErrorCode::AccessDenied: return "import.no_permission";
    case model::ErrorCode::Corrupt: return "import.is_damaged";
    case model::ErrorCode::InvalidValue: return "import.no_day";
    case model::ErrorCode::NotFound:
    case model::ErrorCode::Unsupported: return "import.folder_missing";
    default: return "import.not_complete";
    }
}

Message withReason(std::string_view key, std::string_view reason)
{
    return [key, reason](const Texts & texts) { return texts(key, {{"reason", texts(reason)}}); };
}

std::string dayText(const Texts & texts, const std::optional<std::chrono::year_month_day> & day)
{
    return day ? texts.day(*day) : texts("import.unknown_day");
}

bool isFailed(const core::JobItem & item)
{
    return item.result && !*item.result && item.result->error().code != model::ErrorCode::Cancelled;
}

struct Copied
{
    size_t files = 0;
    size_t photos = 0;
};

Copied copiedIn(const core::Job & job)
{
    Copied copied;
    std::set<fs::path> photos;
    for (const core::JobItem & item : job.items)
        if (item.result && *item.result && !(*item.result)->was_there)
        {
            ++copied.files;
            photos.insert(item.photo.path.parent_path() / item.photo.path.stem());
        }
    copied.photos = photos.size();
    return copied;
}

std::string countText(const Texts & texts, std::string_view of_files, std::string_view of_photos, size_t files, size_t photos)
{
    return photos == 0 || photos == files ? texts.counted(of_files, files) :
        texts.counted(of_photos, photos, {{"files", texts.count(files)}});
}
}

std::string startText(const Texts & texts, size_t files, size_t photos)
{
    return countText(texts, "import.start", "import.start_photos", files, photos);
}

std::string doneNotice(const Texts & texts, const core::Job & job)
{
    const Copied copied = copiedIn(job);
    return countText(texts, "import.done_notice", "import.done_photos_notice", copied.files, copied.photos);
}

std::string amountText(const Texts & texts, const core::FileAmount & amount)
{
    if (amount.files == 0)
        return texts.count(0);
    return texts.counted("import.amount", amount.files, {{"size", sizeText(texts, amount.bytes)}});
}

std::string amountText(const Texts & texts, const core::FileAmount & wanted, const core::FileAmount & all)
{
    if (wanted.files == 0 || wanted == all)
        return amountText(texts, all);
    return texts("import.part", {{"count", texts.count(wanted.files)}, {"all", texts.count(all.files)}, {"size", sizeText(texts, wanted.bytes)}});
}

DialogRow describeDay(const Texts & texts, const core::ImportDay & day, const ImportChoice & choice, const fs::path & root)
{
    const core::FileAmount files = choice.newFiles(day), wanted = choice.wantedFiles(day);
    DialogRow row{.label = dayText(texts, day.day), .has_check = files.files > 0};
    row.is_on = wanted.files > 0;
    row.is_partly = row.is_on && wanted != files;
    row.value = row.has_check ? amountText(texts, wanted, files) : texts("import.nothing_new");
    if (row.has_check && !root.empty() && !day.folder.empty())
    {
        const std::u8string folder = day.folder.lexically_relative(root).generic_u8string();
        row.note.assign(folder.begin(), folder.end());
    }
    return row;
}

std::vector<DialogRow> describeCounts(const Texts & texts, const core::ImportCounts & counts, const ImportChoice & choice,
    size_t photos)
{
    const core::FileAmount wanted = choice.wantedFiles(counts);
    std::string amount = amountText(texts, wanted);
    if (photos > 0 && photos != wanted.files)
        amount = texts.counted("import.photos", photos) + ", " + amount;
    std::vector<DialogRow> rows{{.label = texts("import.chosen"), .value = std::move(amount), .is_strong = true}};
    const auto add = [&](std::string_view key, const core::FileAmount & amount) {
        if (amount.files > 0)
            rows.push_back({texts(key), amountText(texts, amount)});
    };
    add("import.known", counts.known() + (choice.videos ? counts.known_videos : core::FileAmount()));
    add("import.pairs_stay", counts.newFiles().left(choice.files));
    if (!choice.videos)
        add("import.videos_stay", counts.videos);
    add("import.others_stay", counts.others);
    if (!counts.unread_folders.empty())
        rows.push_back({texts("tidy.unread_folders"), texts.count(counts.unread_folders.size()), true});
    return rows;
}

Message whyNotListed(const model::Error & error)
{
    logError("The source of new photos was not listed", error);
    return withReason("import.not_listed", error.code == model::ErrorCode::IoFailure ? "error.source" : reasonOf(error.code));
}

Message whyNotStarted(const model::Error & error)
{
    logError("The import was not started", error);
    switch (error.code)
    {
    case model::ErrorCode::InvalidValue: return simple("import.inside_source");
    case model::ErrorCode::IoFailure: return simple("import.no_room");
    case model::ErrorCode::Busy: return simple("import.running");
    default: return withReason("export.folder_problem", reasonOf(error.code));
    }
}

Message whyNotRead(const model::Error & error)
{
    logError("The collection was not read", error);
    return withReason("import.not_read", error.code == model::ErrorCode::IoFailure ? "error.folder_unreadable" : reasonOf(error.code));
}

bool isSourceGone(const core::Job & job)
{
    return std::ranges::any_of(job.items, [](const core::JobItem & item) {
        return isFailed(item) && item.result->error().code == model::ErrorCode::Disconnected;
    });
}

DialogContent describeImport(const Texts & texts, const core::Job & job)
{
    size_t copied = 0, was_there = 0, failed = 0;
    std::vector<DialogRow> problems;
    for (const core::JobItem & item : job.items)
    {
        const std::string name = core::toUtf8(item.photo.path.filename());
        if (isFailed(item))
        {
            ++failed;
            problems.push_back({name, texts(shortReasonOf(item.result->error().code)), true});
        }
        else if (item.result && *item.result)
        {
            ++((*item.result)->was_there ? was_there : copied);
            if (!(*item.result)->note.empty())
                problems.push_back({name, texts("import.has_note"), true});
        }
    }
    const size_t done = copied + was_there;
    DialogContent content{.title = texts(done == 0 && !job.cancelled ? "import.failed" : job.cancelled ? "import.stopped" :
        failed > 0 ? "import.incomplete" : "import.done")};
    const auto add = [&](std::string_view key, size_t count) {
        if (count > 0)
            content.lines.push_back(texts.counted(key, count));
    };
    if (copied > 0)
        content.lines.push_back(countText(texts, "import.copied", "import.copied_photos", copied, copiedIn(job).photos));
    add("import.was_there", was_there);
    add("import.not_copied", failed);
    if (const size_t rest = job.items.size() - done - failed; job.cancelled)
        add("import.not_reached", rest);
    if (isSourceGone(job))
        content.lines.push_back(texts("import.connect_again"));
    if (!problems.empty())
        content.list = DialogList{.title = texts("import.problems"), .most = problems.size(), .count = problems.size(),
            .row = [problems](size_t row) { return problems[row]; }};
    return content;
}

Message describeCollection(const core::Job & job)
{
    if (job.items.empty() || !job.items.front().result)
        return {};
    const auto & result = *job.items.front().result;
    if (!result)
        return result.error().code == model::ErrorCode::Cancelled ? simple("import.reading_stopped") : whyNotRead(result.error());
    return [found = result->collection](const Texts & texts) {
        std::string text = texts.counted("import.read_done", found.files);
        if (!found.unread_folders.empty())
            text += " " + texts.counted("import.read_unread", found.unread_folders.size());
        return text;
    };
}

std::optional<ImportedPhotos> importedPhotos(const core::Job & job, const fs::path & root)
{
    std::set<fs::path> folders;
    std::vector<fs::path> photos;
    std::set<fs::path> raws;
    const auto nameOf = [](const fs::path & file) { return file.parent_path() / file.stem(); };
    for (const core::JobItem & item : job.items)
        if (item.result && *item.result && core::isRawName((*item.result)->file))
            raws.insert(nameOf((*item.result)->file));
    for (const core::JobItem & item : job.items)
        if (item.result && *item.result && !(*item.result)->was_there)
        {
            const fs::path & file = (*item.result)->file;
            const bool is_tidied = isSamePath(file.parent_path().filename(), core::JPEG_SUBFOLDER);
            folders.insert(is_tidied ? file.parent_path().parent_path() : file.parent_path());
            if (core::isRawName(file) || (core::isJpegName(file) && !is_tidied && !raws.contains(nameOf(file))))
                photos.push_back(file);
        }
    if (folders.empty())
        return std::nullopt;
    const fs::path last = *folders.rbegin();
    fs::path around = last;
    const auto contains = [&](const fs::path & folder) {
        const fs::path relative = folder.lexically_relative(around);
        return !relative.empty() && *relative.begin() != "..";
    };
    while (around.has_relative_path() && !std::ranges::all_of(folders, contains))
        around = around.parent_path();
    ImportedPhotos imported{.has_several_days = folders.size() > 1};
    if (imported.has_several_days && (isSamePath(around, root) || !around.has_relative_path()))
    {
        around = last;
        imported.has_several_days = false;
        imported.other_days.assign(folders.begin(), std::prev(folders.end()));
        std::erase_if(photos, [&](const fs::path & photo) { return photo.parent_path() != last; });
    }
    std::ranges::sort(photos, std::greater());
    imported.folder = std::move(around);
    imported.photos = std::move(photos);
    return imported;
}

Message alsoImported(const std::vector<fs::path> & other_days)
{
    return [other_days](const Texts & texts) {
        std::vector<model::PhotoId> days;
        for (const fs::path & day : other_days)
            days.push_back({day});
        return texts.counted("import.other_days", days.size(), {{"days", namesOf(days)}});
    };
}
}
