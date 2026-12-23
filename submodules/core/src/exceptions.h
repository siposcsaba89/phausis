#pragma once

#include <exception>
#include <expected>
#include <model/error.h>

namespace core
{
/// For work on another thread, where nothing may be thrown. The function returns a model::Result.
template <typename Function>
auto withoutExceptions(Function function) -> decltype(function())
{
    try
    {
        return function();
    }
    catch (const std::exception & error)
    {
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, error.what()});
    }
    catch (...)
    {
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, "unknown error"});
    }
}
}
