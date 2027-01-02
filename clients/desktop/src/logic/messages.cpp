#include "logic/messages.h"

#include <algorithm>
#include <vector>
#include <core/file_system.h>
#include <log/log.h>
#include "logic/controls.h"
#include "logic/log_error.h"

namespace desktop
{
namespace
{
std::string_view reasonOf(model::ErrorCode code)
{
    switch (code)
    {
    case model::ErrorCode::NotFound: return "error.not_found";
    case model::ErrorCode::Unsupported: return "error.unsupported";
    case model::ErrorCode::Corrupt: return "error.corrupt";
    case model::ErrorCode::AccessDenied: return "error.access_denied";
    case model::ErrorCode::IoFailure: return "error.io_failure";
    case model::ErrorCode::GpuFailure: return "error.gpu_failure";
    case model::ErrorCode::Busy: return "error.busy";
    case model::ErrorCode::ReadOnly: return "error.read_only";
    case model::ErrorCode::OutOfMemory: return "error.out_of_memory";
    default: return "error.unknown";
    }
}

Message withReason(std::string_view key, std::string_view reason)
{
    return [key, reason](const Texts & texts) { return texts(key, {{"reason", texts(reason)}}); };
}

Message withName(std::string_view key, const std::string & name)
{
    return [key, name](const Texts & texts) { return texts(key, {{"name", name}}); };
}
}

std::string fileName(const model::PhotoId & photo)
{
    return core::toUtf8(photo.path.filename());
}

Message joined(std::vector<Message> sentences)
{
    if (sentences.empty())
        return {};
    return [sentences = std::move(sentences)](const Texts & texts) {
        std::string result;
        for (const Message & sentence : sentences)
            result += (result.empty() ? "" : " ") + sentence(texts);
        return result;
    };
}

Message simple(std::string_view key)
{
    return [key](const Texts & texts) { return texts(key); };
}

Message couldNotOpen(const std::string & file_name, const model::Error & error)
{
    logError("\"" + file_name + "\" was not opened", error);
    return [file_name, reason = error.code == model::ErrorCode::InvalidValue ? "error.jpeg_of_raw" : reasonOf(error.code)](const Texts & texts) {
        return texts("notice.not_opened", {{"name", file_name}, {"reason", texts(reason)}});
    };
}

Message couldNotOpenFolder(const std::filesystem::path & folder, const model::Error & error)
{
    logError("Folder " + logging::quotedFolder(folder) + " was not opened", error);
    const std::string_view reason = error.code == model::ErrorCode::NotFound ? "error.folder_not_found" :
        error.code == model::ErrorCode::AccessDenied ? "error.access_denied" : "error.folder_unreadable";
    return [folder = core::toUtf8(folder), reason](const Texts & texts) {
        return texts("notice.folder_not_opened", {{"folder", folder}, {"reason", texts(reason)}});
    };
}

Message couldNotChange(const model::Error & error)
{
    logError("The settings were not changed", error);
    switch (error.code)
    {
    case model::ErrorCode::ReadOnly: return simple("notice.read_only");
    case model::ErrorCode::Unsupported: return simple("notice.jpeg_only_shown");
    case model::ErrorCode::InvalidValue: return simple("notice.wrong_value");
    default: return withReason("notice.not_changed", reasonOf(error.code));
    }
}

Message couldNotPickWhite(const model::Error & error)
{
    logError("The white balance was not picked", error);
    switch (error.code)
    {
    case model::ErrorCode::Unsupported:
    case model::ErrorCode::ReadOnly: return couldNotChange(error);
    case model::ErrorCode::StaleRevision: return simple("notice.photo_has_changed");
    case model::ErrorCode::InvalidValue: return simple("notice.not_white");
    default: return simple("notice.white_not_measured");
    }
}

Message couldNotFindWhite(const model::Error & error)
{
    logError("The white balance was not found", error);
    switch (error.code)
    {
    case model::ErrorCode::Unsupported:
    case model::ErrorCode::ReadOnly: return couldNotChange(error);
    case model::ErrorCode::InvalidValue: return simple("notice.no_white_found");
    default: return simple("notice.white_not_measured");
    }
}

Message settingsCopied(const std::string & file_name)
{
    return withName("settings.copied", file_name);
}

Message couldNotCopy(const std::string & file_name, const model::Error & error)
{
    logError("The settings of \"" + file_name + "\" were not copied", error);
    return [file_name, reason = error.code == model::ErrorCode::Unsupported ? "error.jpeg_only_shown" : reasonOf(error.code)](
        const Texts & texts) {
        return texts("settings.not_copied", {{"name", file_name}, {"reason", texts(reason)}});
    };
}

Message describeChange(const core::Job & job, std::string_view success)
{
    struct Group
    {
        size_t count = 0;
        std::string name; /// of the first photo

        void add(const model::PhotoId & photo)
        {
            if (++count == 1)
                name = fileName(photo);
        }
    };
    const bool is_step = job.kind == core::JobKind::UndoGroup || job.kind == core::JobKind::RedoGroup;
    Group done, same, left_out, without_profile, jpegs, failed;
    std::string_view reason;
    for (const core::JobItem & item : job.items)
    {
        if (!item.result)
            continue;
        if (*item.result)
        {
            ((*item.result)->changed ? done : is_step ? left_out : same).add(item.photo);
            if (std::ranges::contains((*item.result)->skipped, model::ParamId::profile))
                without_profile.add(item.photo);
        }
        else if (const model::ErrorCode code = item.result->error().code;
            code == model::ErrorCode::Unsupported && model::isJpegName(item.photo.path))
            jpegs.add(item.photo);
        else if (code != model::ErrorCode::Cancelled)
        {
            failed.add(item.photo);
            if (failed.count == 1)
                reason = reasonOf(code);
        }
    }
    std::vector<Message> sentences;
    const auto add = [&](std::string_view key, const Group & group) {
        if (group.count > 0 && !key.empty())
            sentences.push_back([key, group](const Texts & texts) {
                return texts.counted(key, group.count, {{"name", group.name}});
            });
    };
    add(success, done);
    if (done.count == 0 && !success.empty())
        add("settings.same", same);
    add("settings.changed_since", left_out);
    add("settings.profile_left_out", without_profile);
    add("settings.jpegs_left_out", jpegs);
    if (failed.count > 0)
        sentences.push_back([failed, reason](const Texts & texts) {
            return texts.counted("settings.not_changed", failed.count, {{"name", failed.name}, {"reason", texts(reason)}});
        });
    return joined(std::move(sentences));
}

Message presetSaved(const std::string & name)
{
    return withName("preset.saved", name);
}

Message presetsUnreadable(const model::Error & error)
{
    logError("The presets were not read", error);
    return withReason("preset.not_read", reasonOf(error.code));
}

Message presetsLeftOut(const std::vector<core::UnreadablePreset> & presets)
{
    const std::string_view reason = presets.front().error.code == model::ErrorCode::Unsupported ? "preset.newer" :
        reasonOf(presets.front().error.code);
    return [count = presets.size(), name = presets.front().name, reason](const Texts & texts) {
        return texts.counted("preset.left_out", count, {{"name", name}, {"reason", texts(reason)}});
    };
}

Message whyNoPreset(const model::Error & error)
{
    logError("The preset was not changed", error);
    switch (error.code)
    {
    case model::ErrorCode::AlreadyExists: return simple("preset.taken");
    case model::ErrorCode::InvalidValue: return simple("error.wrong_name");
    case model::ErrorCode::NotFound: return simple("preset.gone");
    case model::ErrorCode::AccessDenied: return simple("error.no_permission");
    default: return simple("error.drive");
    }
}

Message couldNotShow(const model::Error & error)
{
    logError("The picture was not shown", error);
    if (error.code == model::ErrorCode::Unsupported)
        return simple("notice.picture_not_supported");
    return withReason("notice.picture_not_shown", reasonOf(error.code));
}

std::string_view whyWithoutPicture(model::ErrorCode code)
{
    switch (code)
    {
    case model::ErrorCode::Unsupported: return "gallery.unsupported";
    case model::ErrorCode::Corrupt: return "gallery.damaged";
    case model::ErrorCode::OutOfMemory: return "gallery.no_memory";
    default: return "gallery.unreadable";
    }
}

Message correctionsNotApplied(const std::vector<std::string> & names)
{
    for (const std::string & name : names)
        logging::warning("The photo needs the correction {}, which is not supported", name);
    return simple("notice.not_applied");
}

Message detailSkipped()
{
    return simple("notice.detail_skipped");
}

Message couldNotSave(const model::PhotoId & photo)
{
    return withName("notice.not_saved", fileName(photo));
}

Message notANumber(const std::string & text)
{
    return [text](const Texts & texts) { return texts("notice.not_a_number", {{"text", text}}); };
}

Message outOfRange(const core::ParamInfo & info)
{
    return [&info, range = *rangeOf(info)](const Texts & texts) {
        return texts("notice.out_of_range", {{"setting", settingLabel(texts, info)},
            {"from", formatNumber(texts, info, range.min)}, {"to", formatNumber(texts, info, range.max)}});
    };
}

Message describe(const core::Event & event)
{
    const std::string name = fileName(event.photo);
    switch (event.type)
    {
    case core::EventType::ProfileMissing: return withName("notice.profile_missing", name);
    case core::EventType::EditUnreadable: return withName("notice.edits_unreadable", name);
    case core::EventType::EditReadOnly: return withName("notice.read_only_photo", name);
    case core::EventType::ExternalChange: return withName("notice.external_change", name);
    case core::EventType::EditChanged:
    case core::EventType::ImageChanged:
    case core::EventType::ProfilesChanged:
    case core::EventType::MarkChanged:
    case core::EventType::SaveFailed:
    case core::EventType::SaveRecovered:
    case core::EventType::JobChanged:
    case core::EventType::PhotoMoved:
    case core::EventType::PhotoRemoved: break;
    }
    return {};
}

std::string settingLabel(const Texts & texts, const core::ParamInfo & info)
{
    std::string_view name = info.name;
    if (name.starts_with(LOCAL_PREFIX))
        name.remove_prefix(LOCAL_PREFIX.size());
    return texts.find("setting." + std::string(name)).value_or(std::string(info.label));
}

std::string stepLabel(const Texts & texts, const core::HistoryEntry * step)
{
    if (!step || !step->action)
        return step ? step->label : std::string();
    if (const auto * id = std::get_if<model::ParamId>(&*step->action))
        return settingLabel(texts, *core::findParam(*id));
    if (const std::string_view preset = core::presetOf(step->label); !preset.empty())
        return texts("action.apply_preset", {{"name", std::string(preset)}});
    return texts.find("action." + core::nameOf(*step->action)).value_or(step->label);
}
}
