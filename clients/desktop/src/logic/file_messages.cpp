#include "logic/file_messages.h"

#include <algorithm>
#include <map>
#include <utility>
#include <core/file_system.h>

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
    default: return "error.drive";
    }
}

std::string_view reasonOf(core::JobKind kind, model::ErrorCode code)
{
    if (code == model::ErrorCode::Unsupported && kind == core::JobKind::Recycle)
        return "error.not_recyclable";
    if (code == model::ErrorCode::Unsupported && kind == core::JobKind::Move)
        return "error.not_movable";
    if (code == model::ErrorCode::InvalidValue && kind == core::JobKind::MoveJpegs)
        return "error.jpeg_is_doubtful";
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
    default: return {};
    }
}

std::string_view failureOf(core::JobKind kind)
{
    switch (kind)
    {
    case core::JobKind::Recycle: return "files.not_recycled";
    case core::JobKind::MoveJpegs: return "files.jpegs_not_moved";
    default: return "files.not_moved";
    }
}
}

Message whyNotRenamed(const model::Error & error)
{
    return text(reasonOf(core::JobKind::Move, error.code));
}

Message whyNoNewFolder(const model::Error & error)
{
    switch (error.code)
    {
    case model::ErrorCode::AlreadyExists: return text("error.folder_exists");
    case model::ErrorCode::NotFound: return text("error.folder_not_found");
    default: return text(reasonOf(error.code));
    }
}

Message couldNotDeleteFolder(const fs::path & folder, const model::Error & error)
{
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
    return withReason("files.move_not_started", error.code == model::ErrorCode::NotFound ? "error.folder_not_found" :
        reasonOf(core::JobKind::Move, error.code));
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

Message describeResult(const core::Job & job, const fs::path & folder)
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
            done_name = name;
            left.insert(left.end(), result->moved.left.begin(), result->moved.left.end());
        }
        else if (result.error().code != model::ErrorCode::Cancelled && ++failed == 1)
        {
            failed_name = name;
            reason = reasonOf(job.kind, result.error().code);
        }
    }
    std::vector<Message> sentences;
    if (const std::string_view key = successOf(job.kind); !key.empty() && done > 0)
        sentences.push_back([key, done, name = done_name, folder = core::toUtf8(folder)](const Texts & texts) {
            return key == "files.moved" ? texts.counted(key, done, {{"name", name}, {"folder", folder}}) :
                texts.counted(key, done);
        });
    if (copied > 0)
        sentences.push_back([copied, name = copied_name, folder = core::toUtf8(folder), names = failedNames(originals)](
            const Texts & texts) {
            return texts.counted("files.copied", copied, {{"name", name}, {"folder", folder}, {"files", listOf(names)}});
        });
    if (failed > 0)
        sentences.push_back([key = failureOf(job.kind), failed, name = failed_name, reason](const Texts & texts) {
            return texts.counted(key, failed, {{"name", name}, {"reason", texts(reason)}});
        });
    if (Message behind = leftBehind(left))
        sentences.push_back(std::move(behind));
    if (sentences.empty())
        return {};
    return [sentences](const Texts & texts) {
        std::string result;
        for (const Message & sentence : sentences)
            result += (result.empty() ? "" : " ") + sentence(texts);
        return result;
    };
}

std::string sizeText(const Texts & texts, uint64_t bytes)
{
    const double megabytes = double(bytes) / double(1 << 20);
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
