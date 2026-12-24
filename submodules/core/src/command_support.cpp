#include "command_support.h"

#include <cstdint>
#include <memory>
#include "core/param_list.h"
#include "edit_format.h"
#include "text.h"

namespace core
{
namespace
{
Value::Object changeToObject(const CommandResult & result)
{
    return {{"changed", result.changed}, {"revision", result.revision}};
}
}

model::Error safeError(const model::Error & error)
{
    return {error.code, safeText(error.message, MAX_MESSAGE)};
}

Value namesOf(const std::vector<model::ParamId> & settings)
{
    Value::List names;
    for (const model::ParamId id : settings)
        names.push_back(findParam(id)->name);
    return names;
}

Value groupToValue(GroupId group)
{
    return group == GroupId::None ? Value() : Value(toHex(static_cast<uint64_t>(group)));
}

CommandDone withResult(CallDone done, std::function<Value(const CommandResult &)> convert)
{
    return [done = std::move(done), convert = std::move(convert)](model::Result<CommandResult> result) {
        if (!done)
            return;
        if (result)
            done(convert(*result));
        else
            done(std::unexpected(safeError(result.error())));
    };
}

CommandDone withChange(CallDone done)
{
    return withResult(std::move(done), changeToObject);
}

CommandDone withCopied(CallDone done)
{
    return withResult(std::move(done), [](const CommandResult & result) {
        Value::Object object = changeToObject(result);
        object.push_back({"skipped", namesOf(result.skipped)});
        return object;
    });
}

void answerWithPhoto(Workspace & workspace, model::PhotoId photo, Value (*describe)(const Document &), CallDone done, Kinds kinds)
{
    const auto value = std::make_shared<Value>();
    workspace.submit({std::move(photo)}, [describe, kinds, value](Command & command) {
        if (kinds == Kinds::Editable && command.document().isOnlyShown())
            return command.finish(std::unexpected(command.document().checkEditable().error()));
        *value = describe(command.document());
        command.finish(CommandResult{false, command.document().revision()});
    }, withResult(std::move(done), [value](const CommandResult &) { return std::move(*value); }));
}

ArgumentInfo onePhoto()
{
    return photoArgument("photo", "Full path of the photo");
}

ArgumentInfo manyPhotos()
{
    return photosArgument("photos", "Full paths of the photos");
}
}
