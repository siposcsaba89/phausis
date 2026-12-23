#include "logic/messages.h"

#include <core/file_system.h>
#include "logic/controls.h"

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

Message simple(std::string_view key)
{
    return [key](const Texts & texts) { return texts(key); };
}

Message couldNotOpen(const std::string & file_name, const model::Error & error)
{
    return [file_name, reason = reasonOf(error.code)](const Texts & texts) {
        return texts("notice.not_opened", {{"name", file_name}, {"reason", texts(reason)}});
    };
}

Message couldNotOpenFolder(const std::filesystem::path & folder, const model::Error & error)
{
    const std::string_view reason = error.code == model::ErrorCode::NotFound ? "error.folder_not_found" :
        error.code == model::ErrorCode::AccessDenied ? "error.access_denied" : "error.folder_unreadable";
    return [folder = core::toUtf8(folder), reason](const Texts & texts) {
        return texts("notice.folder_not_opened", {{"folder", folder}, {"reason", texts(reason)}});
    };
}

Message couldNotChange(const model::Error & error)
{
    switch (error.code)
    {
    case model::ErrorCode::ReadOnly: return simple("notice.read_only");
    case model::ErrorCode::InvalidValue: return simple("notice.wrong_value");
    default: return withReason("notice.not_changed", reasonOf(error.code));
    }
}

Message couldNotPickWhite(const model::Error & error)
{
    switch (error.code)
    {
    case model::ErrorCode::ReadOnly: return couldNotChange(error);
    case model::ErrorCode::StaleRevision: return simple("notice.photo_has_changed");
    case model::ErrorCode::InvalidValue: return simple("notice.not_white");
    default: return simple("notice.white_not_measured");
    }
}

Message couldNotFindWhite(const model::Error & error)
{
    switch (error.code)
    {
    case model::ErrorCode::ReadOnly: return couldNotChange(error);
    case model::ErrorCode::InvalidValue: return simple("notice.no_white_found");
    default: return simple("notice.white_not_measured");
    }
}

Message couldNotShow(const model::Error & error)
{
    if (error.code == model::ErrorCode::Unsupported)
        return simple("notice.picture_not_supported");
    return withReason("notice.picture_not_shown", reasonOf(error.code));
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
    return texts.find("setting." + std::string(info.name)).value_or(std::string(info.label));
}

std::string stepLabel(const Texts & texts, const core::HistoryEntry * step)
{
    if (!step || !step->action)
        return step ? step->label : std::string();
    if (const auto * id = std::get_if<model::ParamId>(&*step->action))
        return settingLabel(texts, *core::findParam(*id));
    return texts.find("action." + core::nameOf(*step->action)).value_or(step->label);
}
}
