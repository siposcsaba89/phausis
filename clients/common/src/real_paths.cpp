#include "common/real_paths.h"

#include <algorithm>
#include <string>
#include <utility>
#include <variant>

namespace fs = std::filesystem;

namespace common
{
namespace
{
using core::ArgumentInfo;
using core::ArgumentType;
using core::Value;

bool isInside(const fs::path & folder, const fs::path & path)
{
    return std::mismatch(folder.begin(), folder.end(), path.begin(), path.end()).first == folder.end();
}

/// Only to ask for a file on another computer already sends the name of the user there.
bool canBeLookedUp(const fs::path & path, const std::vector<fs::path> & allowed)
{
#ifdef _WIN32
    const std::wstring root = path.root_name().native();
    if (path.relative_path().native().contains(L':') || root.starts_with(L"\\\\?") || root.starts_with(L"\\\\."))
        return false;
    return (root.size() == 2 && root[1] == L':') || std::ranges::contains(allowed, path.root_name(), &fs::path::root_name);
#else
    return path.is_absolute();
#endif
}

class Resolver
{
public:
    Resolver(core::FileSystem & files, const std::optional<std::vector<fs::path>> & allowed) : m_files(files)
    {
        if (!allowed)
            return;
        m_allowed.emplace();
        for (const fs::path & folder : *allowed)
            if (const auto real = m_files.realPath(folder))
                m_allowed->push_back(*real);
    }

    model::Result<void> resolve(const ArgumentInfo & info, Value & value, const std::string & name)
    {
        if (info.type == ArgumentType::Photo || info.type == ArgumentType::Folder)
            return resolvePath(std::get<std::string>(value.data), name);
        if (std::string * source = info.type == ArgumentType::Source ? std::get_if<std::string>(&value.data) : nullptr;
            source && !core::isCameraSource(*source))
            return resolvePath(*source, name);
        if (info.type == ArgumentType::List)
            for (Value & item : std::get<Value::List>(value.data))
                if (auto resolved = resolve(info.content.front(), item, name); !resolved)
                    return resolved;
        if (info.type == ArgumentType::Object)
            return resolveFields(info.content, std::get<Value::Object>(value.data));
        return {};
    }

    model::Result<void> resolveFields(const std::vector<ArgumentInfo> & fields, Value::Object & object)
    {
        for (auto & [name, value] : object)
            if (auto resolved = resolve(*std::ranges::find(fields, name, &ArgumentInfo::name), value, name); !resolved)
                return resolved;
        for (const ArgumentInfo & field : fields)
            if (m_allowed && field.is_allowed_folders && std::ranges::none_of(object, [&](const Value::Field & given) {
                return given.name == field.name;
            }))
            {
                Value::List folders;
                for (const fs::path & folder : *m_allowed)
                    folders.push_back(core::toUtf8(folder));
                object.push_back({field.name, std::move(folders)});
            }
        return {};
    }
private:
    model::Result<void> resolvePath(std::string & text, const std::string & name)
    {
        const fs::path path(std::u8string(text.begin(), text.end()));
        if (m_allowed && !canBeLookedUp(path, *m_allowed))
            return denied(name);
        const auto real = m_files.realPath(path);
        if (m_allowed && (!real || std::ranges::none_of(*m_allowed,
            [&](const fs::path & folder) { return isInside(folder, *real); })))
            return denied(name);
        if (!real)
            return std::unexpected(real.error());
        text = core::toUtf8(*real);
        return {};
    }

    static std::unexpected<model::Error> denied(const std::string & name)
    {
        return std::unexpected(model::Error{model::ErrorCode::AccessDenied,
            name + " does not exist in an allowed folder"});
    }

    core::FileSystem & m_files;
    std::optional<std::vector<fs::path>> m_allowed;
};
}

model::Result<Value::Object> withRealPaths(const core::CommandInfo & command, Value::Object arguments,
    core::FileSystem & files, const std::optional<std::vector<fs::path>> & allowed)
{
    if (const auto resolved = Resolver(files, allowed).resolveFields(command.arguments, arguments); !resolved)
        return std::unexpected(resolved.error());
    return arguments;
}
}
