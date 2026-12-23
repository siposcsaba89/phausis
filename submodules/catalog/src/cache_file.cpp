#include "cache_file.h"

#include <format>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace catalog
{
namespace
{
constexpr int MAX_BUSY = 3;
}

CacheFile::CacheFile(Options options) : m_options(std::move(options))
{
}

bool CacheFile::isOpen()
{
    const std::lock_guard lock(m_mutex);
    return m_database != nullptr;
}

void CacheFile::open()
{
    std::error_code ignored;
    fs::create_directories(m_options.file.parent_path(), ignored);
    auto database = std::make_unique<Database>(m_options.file);
    const int64_t version = database->number("PRAGMA user_version");
    if (version != 0 && version != m_options.version)
    {
        database.reset();
        removeFile();
        database = std::make_unique<Database>(m_options.file);
    }
    database->run("PRAGMA journal_mode = WAL");
    database->run("PRAGMA synchronous = NORMAL");
    database->run(m_options.layout);
    database->run(std::format("PRAGMA user_version = {}", m_options.version).c_str());
    if (m_options.on_open)
        m_options.on_open(*database);
    m_database = std::move(database);
}

void CacheFile::handle(const DatabaseError & error)
{
    if (error.isFull())
        return;
    if (error.isBusy())
    {
        if (++m_busy >= MAX_BUSY)
            giveUp(error);
    }
    else if (error.isDamage() && !m_replaced)
    {
        m_replaced = true;
        m_database.reset();
        removeFile();
        report(std::format("The {} was damaged and starts again: {}", m_options.name, error.what()));
    }
    else
        giveUp(error);
}

void CacheFile::giveUp(const DatabaseError & error)
{
    m_given_up = true;
    m_database.reset();
    report(std::format("PixelLight works without the {}: {}", m_options.name, error.what()));
}

void CacheFile::report(const std::string & message) const
{
    if (m_options.report)
        m_options.report(message);
}

void CacheFile::removeFile() const
{
    std::error_code ignored;
    for (const char * suffix : {"", "-wal", "-shm"})
        fs::remove(fs::path(m_options.file) += suffix, ignored);
}
}
