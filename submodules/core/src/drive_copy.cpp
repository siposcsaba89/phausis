#include "drive_copy.h"

#include <atomic>
#include <format>
#include <iterator>
#include <random>
#include <ranges>
#include <string>
#include <utility>
#include "core/jpeg_pairs.h"
#include "exceptions.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
const std::string_view TEMPORARY = ".pixellight-copying";

/// Different for each run of the program, so that nobody takes the file of another one.
const std::string & markOfRun()
{
    static const std::string mark = std::format(".{:08x}-", std::random_device()());
    return mark;
}

std::string newMark()
{
    static std::atomic<uint32_t> count = 0;
    return markOfRun() + std::to_string(++count);
}

bool isOldCopy(const fs::path & name, const fs::path & file_name)
{
    return isSameName(name.extension(), TEMPORARY) && isSameName(name.stem().stem(), file_name) &&
        !name.stem().extension().native().starts_with(fs::path(markOfRun()).native());
}

bool goOn(uint64_t)
{
    return true;
}
}

DriveCopy::DriveCopy(std::shared_ptr<FileSystem> disk, fs::path folder) :
    m_disk(std::move(disk)), m_folder(std::move(folder))
{
}

DriveCopy::~DriveCopy()
{
    static_cast<void>(withoutExceptions([&]() -> model::Result<void> {
        undo();
        return {};
    }));
}

model::Result<void> DriveCopy::add(const fs::path & original, const fs::path & new_file, const CopyProgress & progress)
{
    fs::path temporary = m_folder / new_file.filename();
    temporary += newMark();
    temporary += TEMPORARY;
    m_items.push_back({original, new_file, std::move(temporary)});
    Item & item = m_items.back();
    const auto stamp = m_disk->copy(original, item.temporary, progress);
    if (!stamp)
    {
        if (stamp.error().code == model::ErrorCode::AlreadyExists)
            m_items.pop_back();
        return std::unexpected(stamp.error());
    }
    item.stamp = *stamp;
    const auto equal = m_disk->countEqual(original, item.temporary, progress);
    if (!equal)
        return std::unexpected(equal.error());
    if (*equal != item.stamp.size || m_disk->size(item.temporary) != item.stamp.size)
        return std::unexpected(model::Error{model::ErrorCode::IoFailure,
            std::format("the copy of {} was not the same as the original", toUtf8(original))});
    return {};
}

bool DriveCopy::isWhole(const Item & item, const fs::path & copy, const CopyProgress & progress)
{
    return m_disk->size(copy) == item.stamp.size && m_disk->countEqual(item.original, copy, progress) == item.stamp.size;
}

model::Result<void> DriveCopy::giveName(Item & item)
{
    const auto renamed = m_disk->rename(item.temporary, item.new_file);
    // Some network drives report a failure for a move they have made.
    if (!renamed && (m_disk->exists(item.temporary) || !isWhole(item, item.new_file, goOn)))
        return renamed;
    const auto stamp = m_disk->stamp(item.new_file);
    if (!stamp || stamp->size != item.stamp.size)
        return std::unexpected(stamp ? model::Error{model::ErrorCode::IoFailure, toUtf8(item.new_file) + " has changed"} :
            stamp.error());
    item.named = *stamp;
    return {};
}

model::Result<void> DriveCopy::nameAll(const fs::path & new_subfolder)
{
    for (const Item & item : m_items)
    {
        const auto now = m_disk->stamp(item.original);
        if (!now)
            return std::unexpected(now.error());
        if (*now != item.stamp)
            return std::unexpected(model::Error{model::ErrorCode::Busy,
                toUtf8(item.original) + " has changed while it was copied"});
    }
    if (!new_subfolder.empty() && m_disk->createFolder(new_subfolder))
        m_made_folder = new_subfolder;
    for (Item & item : m_items | std::views::reverse)
        if (const auto named = giveName(item); !named)
            return named;
    return {};
}

std::vector<LeftFile> DriveCopy::removeOriginals()
{
    std::vector<VerifiedCopy> copies;
    const auto add = [&](const Item & item) {
        copies.push_back(VerifiedCopy(item.original, item.stamp, item.new_file, item.named.value()));
    };
    add(m_items.front());
    for (const Item & item : m_items | std::views::drop(1) | std::views::reverse)
        add(item);
    m_is_final = true;
    std::vector<LeftFile> left;
    const auto removed = withoutExceptions([&]() -> model::Result<void> {
        left = m_disk->removeCopied(copies);
        return {};
    });
    if (!removed)
        for (const VerifiedCopy & copy : copies)
            if (m_disk->exists(copy.original()))
                left.push_back({copy.original(), removed.error().message, true});
    return left;
}

std::vector<fs::path> DriveCopy::undo()
{
    std::vector<fs::path> left;
    if (std::exchange(m_is_final, true))
        return left;
    const bool is_there = m_disk->realPath(m_folder).has_value();
    for (const Item & item : m_items)
    {
        if (item.named && m_disk->stamp(item.new_file) != *item.named && is_there)
            continue;
        const fs::path & file = item.named ? item.new_file : item.temporary;
        const auto removed = m_disk->remove(file);
        if (!removed && (removed.error().code != model::ErrorCode::NotFound || !is_there))
            left.push_back(file);
    }
    if (!m_made_folder.empty())
        static_cast<void>(m_disk->removeEmptyFolder(m_made_folder));
    return left;
}

std::vector<fs::path> DriveCopy::removeOldCopies()
{
    std::vector<fs::path> left;
    for (const fs::path & name : m_disk->fileNames(m_folder).value_or(std::vector<fs::path>()))
        for (const Item & item : m_items)
        {
            if (!isOldCopy(name, item.new_file.filename()))
                continue;
            const fs::path file = m_folder / name;
            const auto size = m_disk->size(file);
            if (!size || m_disk->countEqual(item.new_file, file, goOn) != *size || !m_disk->remove(file))
                left.push_back(file);
        }
    return left;
}
}
