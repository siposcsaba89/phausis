#include "logic/file_messages.h"

#include <algorithm>
#include <map>
#include <utility>
#include <core/file_system.h>
#include <log/log.h>
#include "logic/log_error.h"
#include "logic/look_messages.h"
#include "logic/messages.h"

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
constexpr size_t MOST_NAMES = 3;

std::string_view reasonOf(model::ErrorCode code)
{
    switch (code)
    {
    case model::ErrorCode::NotFound: return "error.not_found";
    case model::ErrorCode::Corrupt: return "error.corrupt";
    case model::ErrorCode::AccessDenied: return "error.no_permission";
    case model::ErrorCode::AlreadyExists: return "error.already_exists";
    case model::ErrorCode::InvalidValue: return "error.wrong_name";
    case model::ErrorCode::Busy: return "error.busy";
    case model::ErrorCode::OutOfMemory: return "error.out_of_memory";
    default: return "error.drive";
    }
}

std::string_view reasonOf(core::JobKind kind, model::ErrorCode code, const fs::path & photo = {})
{
    if (code == model::ErrorCode::AlreadyExists && kind == core::JobKind::Move && model::isJpegName(photo))
        return "error.jpeg_name_taken";
    if (code == model::ErrorCode::Unsupported && kind == core::JobKind::Recycle)
        return core::hasRecycleBin() ? "error.not_recyclable" : "error.no_recycle_bin";
    if (code == model::ErrorCode::Unsupported && kind == core::JobKind::Move)
        return "error.not_movable";
    if (code == model::ErrorCode::InvalidValue && kind == core::JobKind::MoveJpegs)
        return "error.jpeg_is_doubtful";
    if (code == model::ErrorCode::Unsupported && kind == core::JobKind::Export)
        return "error.unsupported";
    if (code == model::ErrorCode::GpuFailure && kind == core::JobKind::Export)
        return "error.gpu_failure";
    if (code == model::ErrorCode::OutOfMemory && kind == core::JobKind::Export)
        return "error.export_out_of_memory";
    return reasonOf(code);
}

Message text(std::string_view key)
{
    return [key](const Texts & texts) { return texts(key); };
}

Message withReason(std::string_view key, std::string_view reason)
{
    return [key, reason](const Texts & texts) { return texts(key, {{"reason", texts(reason)}}); };
}

std::string_view doubtText(core::PairDoubt doubt)
{
    using enum core::PairDoubt;
    switch (doubt)
    {
    case SeveralPhotos: return "doubt.several_photos";
    case SeveralJpegs: return "doubt.several_jpegs";
    case HasOwnFiles: return "doubt.has_own_files";
    case IsLink: return "doubt.is_link";
    case OtherFileTime: return "doubt.other_file_time";
    case Exported: return "doubt.exported";
    case ExportsUnknown: return "doubt.exports_unknown";
    case OtherProgram: return "doubt.other_program";
    case JpegUnreadable: return "doubt.jpeg_unreadable";
    case PhotoUnreadable: return "doubt.photo_unreadable";
    case NoCaptureData: return "doubt.no_capture_data";
    case OtherCaptureTime: return "doubt.other_capture_time";
    case OtherCamera: return "doubt.other_camera";
    }
    std::unreachable();
}

std::vector<std::string> failedNames(const std::vector<core::LeftFile> & left)
{
    std::vector<std::string> names;
    for (const core::LeftFile & file : left)
        if (file.failed)
            names.push_back(core::toUtf8(file.file.filename()));
    return names;
}

std::string listOf(const std::vector<std::string> & names)
{
    std::string list;
    for (size_t i = 0; i < std::min(names.size(), MOST_NAMES); ++i)
        list += (i > 0 ? ", " : "") + names[i];
    return names.size() > MOST_NAMES ? list + ", \xE2\x80\xA6" : list;
}

std::string_view successOf(core::JobKind kind)
{
    switch (kind)
    {
    case core::JobKind::Move: return "files.moved";
    case core::JobKind::MoveJpegs: return "files.jpegs_moved";
    case core::JobKind::Export: return "files.exported";
    default: return {};
    }
}

std::string_view failureOf(core::JobKind kind)
{
    switch (kind)
    {
    case core::JobKind::Recycle: return "files.not_recycled";
    case core::JobKind::MoveJpegs: return "files.jpegs_not_moved";
    case core::JobKind::Export: return "files.not_exported";
    default: return "files.not_moved";
    }
}

std::string_view titleOf(core::JobKind kind)
{
    switch (kind)
    {
    case core::JobKind::Export: return "progress.exporting";
    case core::JobKind::Import: return "progress.importing";
    case core::JobKind::ReadCollection: return "progress.reading";
    case core::JobKind::Rename: return "progress.renaming";
    case core::JobKind::Recycle: return "progress.recycling";
    case core::JobKind::MoveJpegs: return "progress.jpegs";
    case core::JobKind::Change: return "progress.changing";
    case core::JobKind::UndoGroup: return "progress.undoing";
    case core::JobKind::RedoGroup: return "progress.redoing";
    case core::JobKind::LearnLook:
    case core::JobKind::CheckLookPhotos: return "progress.learning_look";
    default: return "progress.moving";
    }
}
}

Message whyNotRenamed(const fs::path & photo, const model::Error & error)
{
    logError("Not renamed or moved", error);
    return text(reasonOf(core::JobKind::Move, error.code, photo));
}

Message whyNoNewFolder(const model::Error & error)
{
    logError("The folder was not made or renamed", error);
    switch (error.code)
    {
    case model::ErrorCode::AlreadyExists: return text("error.folder_exists");
    case model::ErrorCode::NotFound: return text("error.folder_not_found");
    default: return text(reasonOf(error.code));
    }
}

Message couldNotDeleteFolder(const fs::path & folder, const model::Error & error)
{
    logError("Folder " + logging::quotedFolder(folder) + " was not deleted", error);
    std::string_view reason = reasonOf(error.code);
    switch (error.code)
    {
    case model::ErrorCode::NotEmpty: reason = "error.folder_not_empty"; break;
    case model::ErrorCode::NotFound: reason = "error.folder_not_found"; break;
    case model::ErrorCode::Unsupported: reason = "error.folder_is_link"; break;
    case model::ErrorCode::Busy: reason = "error.folder_busy"; break;
    default: break;
    }
    return [folder = core::toUtf8(folder.filename()), reason](const Texts & texts) {
        return texts("files.folder_not_deleted", {{"folder", folder}, {"reason", texts(reason)}});
    };
}

Message couldNotMove(const model::Error & error)
{
    logError("The move was not started", error);
    return withReason("files.move_not_started", error.code == model::ErrorCode::NotFound ? "error.folder_not_found" :
        reasonOf(core::JobKind::Move, error.code));
}

Message whyNotThisFolder(const model::Error & error)
{
    logError("The export was not started", error);
    return withReason("export.folder_problem", error.code == model::ErrorCode::NotFound ? "error.folder_not_found" :
        reasonOf(core::JobKind::Export, error.code));
}

Message leftBehind(const std::vector<core::LeftFile> & left)
{
    const std::vector<std::string> names = failedNames(left);
    if (names.empty())
        return {};
    return [names](const Texts & texts) {
        return texts.counted("files.left_behind", names.size(), {{"files", listOf(names)}});
    };
}

Message describeResult(const core::Job & job, const std::string & folder)
{
    size_t done = 0, copied = 0, failed = 0;
    std::string done_name, copied_name, failed_name;
    std::string_view reason;
    std::vector<core::LeftFile> left, originals;
    for (const core::JobItem & item : job.items)
    {
        if (!item.result)
            continue;
        const std::string name = core::toUtf8(item.photo.path.filename());
        if (const auto & result = *item.result; result && result->moved.is_copy)
        {
            ++copied;
            copied_name = name;
            originals.insert(originals.end(), result->moved.left.begin(), result->moved.left.end());
        }
        else if (result)
        {
            ++done;
            done_name = job.kind == core::JobKind::Export ? core::toUtf8(result->file.filename()) : name;
            left.insert(left.end(), result->moved.left.begin(), result->moved.left.end());
        }
        else if (result.error().code != model::ErrorCode::Cancelled && ++failed == 1)
        {
            failed_name = name;
            reason = reasonOf(job.kind, result.error().code, item.photo.path);
        }
    }
    std::vector<Message> sentences;
    if (const std::string_view key = successOf(job.kind); !key.empty() && done > 0)
        sentences.push_back([key, done, name = done_name, folder](const Texts & texts) {
            if (key == "files.exported")
                return texts(done == 1 ? "files.file_exported" : key, {{"name", name}, {"count", texts.count(done)},
                    {"folder", folder}});
            return key == "files.jpegs_moved" ? texts.counted(key, done) :
                texts.counted(key, done, {{"name", name}, {"folder", folder}});
        });
    if (copied > 0)
        sentences.push_back([copied, name = copied_name, folder, names = failedNames(originals)](
            const Texts & texts) {
            return texts.counted("files.copied", copied, {{"name", name}, {"folder", folder}, {"files", listOf(names)}});
        });
    if (failed > 0)
        sentences.push_back([key = failureOf(job.kind), failed, name = failed_name, reason](const Texts & texts) {
            return texts.counted(key, failed, {{"name", name}, {"reason", texts(reason)}});
        });
    if (Message behind = leftBehind(left))
        sentences.push_back(std::move(behind));
    return joined(std::move(sentences));
}

Message describeRenaming(const core::Job & job, bool back)
{
    struct Group
    {
        size_t count = 0;
        std::string name; /// of the first photo

        void add(const fs::path & photo)
        {
            if (++count == 1)
                name = core::toUtf8(photo.filename());
        }
    };
    Group done, other_name, changed_since, failed;
    std::string_view reason;
    std::vector<core::LeftFile> left;
    for (const core::JobItem & item : job.items)
    {
        if (!item.result)
            continue;
        if (const auto & result = *item.result; result && result->changed)
        {
            (result->moved.has_other_name ? other_name : done).add(result->file);
            left.insert(left.end(), result->moved.left.begin(), result->moved.left.end());
        }
        else if (result)
            changed_since.add(item.photo.path);
        else if (result.error().code != model::ErrorCode::Cancelled)
        {
            failed.add(item.photo.path);
            if (failed.count == 1)
                reason = reasonOf(core::JobKind::Move, result.error().code, item.photo.path);
        }
    }
    std::vector<Message> sentences;
    const auto add = [&](std::string_view key, const Group & group) {
        if (group.count > 0)
            sentences.push_back([key, group](const Texts & texts) {
                return texts.counted(key, group.count, {{"name", group.name}});
            });
    };
    add(back ? "files.old_names" : "files.renamed", done);
    add("files.other_name", other_name);
    add("settings.changed_since", changed_since);
    if (failed.count > 0)
        sentences.push_back([failed, reason](const Texts & texts) {
            return texts.counted("files.not_renamed", failed.count, {{"name", failed.name}, {"reason", texts(reason)}});
        });
    if (Message behind = leftBehind(left))
        sentences.push_back(std::move(behind));
    return joined(std::move(sentences));
}

DialogContent describeProgress(const Texts & texts, const core::Job & job, std::function<void()> cancel)
{
    const size_t done = job.finishedItems();
    const size_t count = job.items.size();
    const bool is_look = job.kind == core::JobKind::LearnLook;
    const bool can_go_on = is_look || job.kind == core::JobKind::Export || job.kind == core::JobKind::Import;
    const std::string stage = count == 1 ? describeStage(texts, job.items.front().stage) : std::string();
    DialogContent content{.title = texts(titleOf(job.kind)),
        .lines = {job.cancelled ? texts("progress.stopping") : !stage.empty() ? stage : is_look ? texts("look.looking") : count == 1 ? core::toUtf8(job.items.front().photo.path.filename()) :
            texts(job.kind == core::JobKind::Import ? "progress.files" : "progress.count", {{"done", texts.count(done)}, {"count", texts.count(count)}})},
        .buttons = {{.label = texts(can_go_on ? "button.stop" : "button.cancel"), .action = cancel, .is_default = true,
            .is_enabled = !job.cancelled}},
        .cancel = cancel};
    if (count > 1)
        content.progress = job.progress();
    return content;
}

std::string namesOf(const std::vector<model::PhotoId> & photos)
{
    std::string names;
    for (size_t i = 0; i < std::min(photos.size(), MOST_NAMES); ++i)
        names += (i > 0 ? ", " : "") + core::toUtf8(photos[i].path.filename());
    if (photos.size() > MOST_NAMES)
        names += ", \xE2\x80\xA6";
    return names;
}

std::string sizeText(const Texts & texts, uint64_t bytes)
{
    const double megabytes = bytes == 0 ? 0.0 : std::max(double(bytes) / double(1 << 20), 0.1);
    if (megabytes < 1000.0)
        return texts("format.megabytes", {{"number", texts.number(megabytes, megabytes < 10.0 ? 1 : 0)}});
    return texts("format.gigabytes", {{"number", texts.number(megabytes / 1024.0, 1)}});
}

std::vector<fs::path> sureJpegs(const core::PairedJpegs & found)
{
    std::vector<fs::path> jpegs;
    for (const core::PairedJpeg & pair : found.pairs)
        if (!pair.doubt)
            jpegs.push_back(pair.jpeg);
    return jpegs;
}

std::vector<DialogRow> describePairs(const Texts & texts, const core::PairedJpegs & found)
{
    size_t sure = 0;
    uint64_t size = 0;
    std::map<core::PairDoubt, size_t> doubts;
    for (const core::PairedJpeg & pair : found.pairs)
        if (pair.doubt)
            ++doubts[*pair.doubt];
        else
        {
            ++sure;
            size += pair.size;
        }
    std::vector<DialogRow> rows{{texts("tidy.sure"), texts("tidy.count_and_size", {{"count", texts.count(sure)},
        {"size", sizeText(texts, size)}}), true}};
    if (!doubts.empty())
        rows.push_back({texts("tidy.doubtful"), texts.count(found.pairs.size() - sure), true});
    std::vector<std::pair<core::PairDoubt, size_t>> sorted(doubts.begin(), doubts.end());
    std::ranges::stable_sort(sorted, std::greater(), &std::pair<core::PairDoubt, size_t>::second);
    for (const auto & [doubt, count] : sorted)
        rows.push_back({texts(doubtText(doubt)), texts.count(count)});
    if (!found.unread_folders.empty())
        rows.push_back({texts("tidy.unread_folders"), texts.count(found.unread_folders.size()), true});
    return rows;
}
}
