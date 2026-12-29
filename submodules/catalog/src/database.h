#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

struct sqlite3;
struct sqlite3_stmt;

namespace catalog
{
class DatabaseError : public std::runtime_error
{
public:
    DatabaseError(sqlite3 * database, int code);

    /// Another program uses the file now.
    bool isBusy() const;
    bool isDamage() const;
    bool isFull() const;
private:
    int m_code;
};

/// Everything throws DatabaseError. Belongs to one thread at a time.
class Database
{
public:
    class Query
    {
    public:
        Query(Database & database, const char * sql);

        Query & bind(int64_t value);
        Query & bind(double value);
        Query & bind(const std::string & text);
        Query & bind(std::span<const std::byte> bytes);
        Query & bindNothing();
        /// False when there are no more rows.
        bool next();
        int64_t number(int column) const;
        double real(int column) const;
        bool isNothing(int column) const;
        std::vector<std::byte> bytes(int column) const;
        std::string text(int column) const;
    private:
        struct Finalize
        {
            void operator()(sqlite3_stmt * statement) const;
        };

        void check(int code) const;

        sqlite3 * m_database;
        std::unique_ptr<sqlite3_stmt, Finalize> m_statement;
        int m_bound = 0;
    };

    explicit Database(const std::filesystem::path & file);

    void run(const char * sql);
    /// Of a text, a blob, a row and what an expression makes.
    void limitLength(int bytes);
    int64_t number(const char * sql);
private:
    struct Close
    {
        void operator()(sqlite3 * database) const;
    };

    std::unique_ptr<sqlite3, Close> m_database;
};

/// Takes everything back unless commit() is called.
class Transaction
{
public:
    explicit Transaction(Database & database);
    ~Transaction();
    Transaction(const Transaction &) = delete;
    Transaction & operator=(const Transaction &) = delete;

    void commit();
private:
    Database & m_database;
    bool m_committed = false;
};
}
