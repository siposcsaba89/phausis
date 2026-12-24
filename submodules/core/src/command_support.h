#pragma once

#include <cstddef>
#include <functional>
#include <utility>
#include <vector>
#include "arguments.h"
#include "core/command_list.h"
#include "core/commands.h"
#include "core/document.h"

namespace core
{
inline constexpr size_t MAX_TEXT = 200;
inline constexpr size_t MAX_MESSAGE = 1000;

enum class Kinds
{
    All,
    Editable
};

model::Error safeError(const model::Error & error);
Value namesOf(const std::vector<model::ParamId> & settings);
Value groupToValue(GroupId group);

CommandDone withResult(CallDone done, std::function<Value(const CommandResult &)> convert);
CommandDone withChange(CallDone done);
/// For commands that copy settings.
CommandDone withCopied(CallDone done);

template <typename T>
std::function<void(model::Result<T>)> withValue(CallDone done, Value (*describe)(T))
{
    return [done = std::move(done), describe](model::Result<T> result) {
        if (!done)
            return;
        if (result)
            done(describe(std::move(*result)));
        else
            done(std::unexpected(safeError(result.error())));
    };
}

/// Answers with what the function returns for the photo.
void answerWithPhoto(Workspace & workspace, model::PhotoId photo, Value (*describe)(const Document &), CallDone done,
    Kinds kinds = Kinds::Editable);

template <Value (*describe)(const Document &), Kinds kinds = Kinds::Editable>
void readHandler(Workspace & workspace, const Value::Object & arguments, Origin, CallDone done)
{
    answerWithPhoto(workspace, Arguments(arguments).photo("photo"), describe, std::move(done), kinds);
}

ArgumentInfo onePhoto();
ArgumentInfo manyPhotos();
}
