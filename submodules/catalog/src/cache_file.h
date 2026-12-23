#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include "database.h"

namespace catalog
{
/// A database whose content can be found again. Opened with the first use. A damaged file, or one of another version, is
/// replaced once, and without a usable one nothing is kept.
class CacheFile
{
public:
    struct Options
    {
        std::filesystem::path file;
        int version = 1; /// raised when the layout or the content changes
        const char * layout = "";
        std::string name; /// for the messages
        std::function<void(const std::string &)> report = {}; /// gets one message when something is wrong
        std::function<void(Database &)> on_open = {};
    };

    explicit CacheFile(Options options);

    /// After a problem it returns an empty value. One caller at a time.
    template <typename Function>
    auto use(Function function) -> decltype(function(std::declval<Database &>()))
    {
        const std::lock_guard lock(m_mutex);
        if (m_given_up)
            return {};
        try
        {
            if (!m_database)
                open();
            auto result = function(*m_database);
            m_busy = 0;
            return result;
        }
        catch (const DatabaseError & error)
        {
            handle(error);
        }
        return {};
    }
    bool isOpen();
private:
    void open();
    void handle(const DatabaseError & error);
    void giveUp(const DatabaseError & error);
    void report(const std::string & message) const;
    void removeFile() const;

    const Options m_options;
    std::mutex m_mutex;
    std::unique_ptr<Database> m_database;
    int m_busy = 0;
    bool m_replaced = false;
    bool m_given_up = false;
};
}
