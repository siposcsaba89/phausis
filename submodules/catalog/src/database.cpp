#include "database.h"

#include <sqlite3.h>

namespace catalog
{
namespace
{
constexpr int LONGEST_WAIT = 50; /// milliseconds
}

DatabaseError::DatabaseError(sqlite3 * database, int code) :
    std::runtime_error(database ? sqlite3_errmsg(database) : sqlite3_errstr(code)), m_code(code & 0xff)
{
}

bool DatabaseError::isBusy() const
{
    return m_code == SQLITE_BUSY || m_code == SQLITE_LOCKED;
}

bool DatabaseError::isDamage() const
{
    return m_code == SQLITE_CORRUPT || m_code == SQLITE_NOTADB || m_code == SQLITE_ERROR ||
        m_code == SQLITE_MISMATCH;
}

bool DatabaseError::isFull() const
{
    return m_code == SQLITE_FULL;
}

void Database::Query::Finalize::operator()(sqlite3_stmt * statement) const
{
    sqlite3_finalize(statement);
}

Database::Query::Query(Database & database, const char * sql) :
    m_database(database.m_database.get())
{
    sqlite3_stmt * statement = nullptr;
    const int code = sqlite3_prepare_v2(m_database, sql, -1, &statement, nullptr);
    m_statement.reset(statement);
    check(code);
}

void Database::Query::check(int code) const
{
    if (code != SQLITE_OK)
        throw DatabaseError(m_database, code);
}

Database::Query & Database::Query::bind(int64_t value)
{
    check(sqlite3_bind_int64(m_statement.get(), ++m_bound, value));
    return *this;
}

Database::Query & Database::Query::bind(double value)
{
    check(sqlite3_bind_double(m_statement.get(), ++m_bound, value));
    return *this;
}

Database::Query & Database::Query::bind(const std::string & text)
{
    check(sqlite3_bind_text(m_statement.get(), ++m_bound, text.data(), int(text.size()), SQLITE_TRANSIENT));
    return *this;
}

Database::Query & Database::Query::bind(std::span<const std::byte> bytes)
{
    check(sqlite3_bind_blob64(m_statement.get(), ++m_bound, bytes.data(), bytes.size(), SQLITE_TRANSIENT));
    return *this;
}

Database::Query & Database::Query::bindNothing()
{
    check(sqlite3_bind_null(m_statement.get(), ++m_bound));
    return *this;
}

bool Database::Query::next()
{
    const int code = sqlite3_step(m_statement.get());
    if (code != SQLITE_ROW && code != SQLITE_DONE)
        throw DatabaseError(m_database, code);
    return code == SQLITE_ROW;
}

int64_t Database::Query::number(int column) const
{
    return sqlite3_column_int64(m_statement.get(), column);
}

double Database::Query::real(int column) const
{
    return sqlite3_column_double(m_statement.get(), column);
}

bool Database::Query::isNothing(int column) const
{
    return sqlite3_column_type(m_statement.get(), column) == SQLITE_NULL;
}

std::vector<std::byte> Database::Query::bytes(int column) const
{
    const auto * data = static_cast<const std::byte *>(sqlite3_column_blob(m_statement.get(), column));
    return {data, data + sqlite3_column_bytes(m_statement.get(), column)};
}

std::string Database::Query::text(int column) const
{
    const auto * data = reinterpret_cast<const char *>(sqlite3_column_text(m_statement.get(), column));
    return data ? std::string(data, size_t(sqlite3_column_bytes(m_statement.get(), column))) : std::string();
}

void Database::Close::operator()(sqlite3 * database) const
{
    sqlite3_close(database);
}

Database::Database(const std::filesystem::path & file)
{
    const std::u8string name = file.u8string();
    sqlite3 * database = nullptr;
    const int code = sqlite3_open_v2(reinterpret_cast<const char *>(name.c_str()), &database,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr);
    m_database.reset(database);
    if (code != SQLITE_OK)
        throw DatabaseError(database, code);
    sqlite3_busy_timeout(database, LONGEST_WAIT);
}

void Database::run(const char * sql)
{
    const int code = sqlite3_exec(m_database.get(), sql, nullptr, nullptr, nullptr);
    if (code != SQLITE_OK)
        throw DatabaseError(m_database.get(), code);
}

void Database::limitLength(int bytes)
{
    sqlite3_limit(m_database.get(), SQLITE_LIMIT_LENGTH, bytes);
}

int64_t Database::number(const char * sql)
{
    Query query(*this, sql);
    return query.next() ? query.number(0) : 0;
}

Transaction::Transaction(Database & database) : m_database(database)
{
    m_database.run("BEGIN IMMEDIATE");
}

Transaction::~Transaction()
{
    if (!m_committed)
        try
        {
            m_database.run("ROLLBACK");
        }
        catch (const DatabaseError &)
        {
        }
}

void Transaction::commit()
{
    m_database.run("COMMIT");
    m_committed = true;
}
}
