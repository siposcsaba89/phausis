#include "logic/messages.h"

#include <format>
#include <core/file_system.h>

namespace desktop
{
namespace
{
const char * reasonOf(model::ErrorCode code)
{
    switch (code)
    {
    case model::ErrorCode::NotFound: return "The file does not exist.";
    case model::ErrorCode::Unsupported: return "This kind of file is not supported.";
    case model::ErrorCode::Corrupt: return "The file is damaged or not complete.";
    case model::ErrorCode::AccessDenied: return "You do not have permission to read it.";
    case model::ErrorCode::IoFailure: return "The file could not be read. Check that the drive is connected.";
    case model::ErrorCode::GpuFailure: return "The graphics chip reported a problem.";
    default: return "Something went wrong.";
    }
}
}

std::string fileName(const model::PhotoId & photo)
{
    return core::toUtf8(photo.path.filename());
}

std::string couldNotOpen(const std::string & file_name, const model::Error & error)
{
    return std::format("{} could not be opened. {}", file_name, reasonOf(error.code));
}

std::string couldNotOpenFolder(const std::filesystem::path & folder, const model::Error & error)
{
    const char * reason = error.code == model::ErrorCode::NotFound ?
        "It does not exist any more, or the drive is not connected." : error.code == model::ErrorCode::AccessDenied ?
        "You do not have permission to read it." : "It could not be read. Check that the drive is connected.";
    return std::format("The folder {} could not be opened. {}", core::toUtf8(folder), reason);
}

std::string couldNotChange(const model::Error & error)
{
    switch (error.code)
    {
    case model::ErrorCode::ReadOnly:
        return "The edits of this photo were saved by a newer PixelLight. They can be viewed but not changed.";
    case model::ErrorCode::InvalidValue: return std::format("This value cannot be used: {}.", error.message);
    default: return std::format("The change was not made: {}.", error.message);
    }
}

std::string couldNotPickWhite(const model::Error & error)
{
    switch (error.code)
    {
    case model::ErrorCode::ReadOnly: return couldNotChange(error);
    case model::ErrorCode::StaleRevision: return "The photo has just changed. Please click again.";
    case model::ErrorCode::InvalidValue:
        return "The white balance cannot be measured here. Click something grey or white that is not too dark.";
    default: return "The white balance could not be measured.";
    }
}

std::string couldNotFindWhite(const model::Error & error)
{
    switch (error.code)
    {
    case model::ErrorCode::ReadOnly: return couldNotChange(error);
    case model::ErrorCode::InvalidValue:
        return "No white balance could be found for this photo. Pick something grey or white in it instead.";
    default: return "The white balance could not be measured.";
    }
}

std::string couldNotShow(const model::Error & error)
{
    if (error.code == model::ErrorCode::Unsupported)
        return "This version of PixelLight cannot show the picture. Your edits are saved all the same.";
    return std::format("The picture could not be shown. {}", reasonOf(error.code));
}

std::string couldNotSave(const model::PhotoId & photo)
{
    return std::format("The edits of {} could not be saved. PixelLight tries again by itself.", fileName(photo));
}

std::string undoHint(const std::string & label)
{
    return std::format("Undo {} (Ctrl+Z)", label);
}

std::string redoHint(const std::string & label)
{
    return std::format("Redo {} (Ctrl+Y)", label);
}

std::string describe(const core::Event & event)
{
    const std::string name = fileName(event.photo);
    switch (event.type)
    {
    case core::EventType::ProfileMissing:
        return std::format("The colour profile of {} is missing. The standard profile is shown instead.", name);
    case core::EventType::EditUnreadable:
        return std::format("The saved edits of {} could not be read. The damaged file was kept under another name.",
            name);
    case core::EventType::EditReadOnly:
        return std::format("The edits of {} were saved by a newer PixelLight. They can be viewed but not changed.",
            name);
    case core::EventType::ExternalChange:
        return std::format("Another program changed the edits of {}. Its version is shown, and undo brings yours back.",
            name);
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
}
