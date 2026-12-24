#pragma once

#include "rawdecode/rawdecode.h"

#include <cstddef>
#include <fstream>
#include <map>
#include <stdexcept>

namespace rawdecode
{

class Error : public std::runtime_error
{
public:
    Error(Status status, const std::string & what) : std::runtime_error(what), m_status(status) {}
    Status status() const { return m_status; }

private:
    Status m_status;
};

class Reader
{
public:
    virtual ~Reader() {}
    virtual uint64_t size() const = 0;
    std::vector<uint8_t> read(uint64_t offset, uint64_t count);

protected:
    virtual void readInto(uint64_t offset, size_t count, uint8_t * out) = 0;
};

class FileReader : public Reader
{
public:
    explicit FileReader(const std::filesystem::path & path);
    uint64_t size() const override { return m_size; }

private:
    void readInto(uint64_t offset, size_t count, uint8_t * out) override;
    std::ifstream m_stream;
    uint64_t m_size = 0;
};

class MemoryReader : public Reader
{
public:
    explicit MemoryReader(std::vector<uint8_t> data) : m_data(std::move(data)) {}
    uint64_t size() const override { return m_data.size(); }

private:
    void readInto(uint64_t offset, size_t count, uint8_t * out) override;
    std::vector<uint8_t> m_data;
};

inline uint16_t u16(const uint8_t * p) { return uint16_t(p[0] | p[1] << 8); }
inline uint32_t u32(const uint8_t * p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

enum class ByteOrder
{
    Little,
    Big
};

inline uint16_t u16(const uint8_t * p, ByteOrder order)
{
    return order == ByteOrder::Little ? u16(p) : uint16_t(p[0] << 8 | p[1]);
}
inline uint32_t u32(const uint8_t * p, ByteOrder order)
{
    return order == ByteOrder::Little ? u32(p) : uint32_t(u16(p, order)) << 16 | u16(p + 2, order);
}

/// TIFF directory.
class Ifd
{
public:
    /// Value offsets are relative to base, which may be negative for blocks cut out of a file.
    Ifd(Reader & reader, uint64_t offset, int64_t base = 0, ByteOrder order = ByteOrder::Little);
    /// The first directory behind a TIFF header, which is also where its offsets count from.
    static Ifd atHeader(Reader & reader, uint64_t header);

    bool has(uint16_t tag) const { return m_entries.count(tag) != 0; }
    std::vector<int64_t> values(uint16_t tag, size_t min_count = 1) const;
    int64_t value(uint16_t tag) const { return values(tag)[0]; }
    int64_t value(uint16_t tag, int64_t fallback) const { return has(tag) ? value(tag) : fallback; }
    std::string text(uint16_t tag) const;
    /// An unsigned fraction.
    double fraction(uint16_t tag) const { return fractions(tag, 1)[0]; }
    std::vector<double> fractions(uint16_t tag, size_t count) const;
    uint64_t dataOffset(uint16_t tag) const;
    uint32_t count(uint16_t tag) const { return entry(tag).count; }
    std::vector<uint8_t> bytes(uint16_t tag, size_t min_count) const;
    uint32_t next() const { return m_next; }
    ByteOrder byteOrder() const { return m_order; }

private:
    struct Entry
    {
        uint16_t type;
        uint32_t count;
        uint64_t offset;
    };
    const Entry & entry(uint16_t tag) const;

    Reader & m_reader;
    ByteOrder m_order;
    std::map<uint16_t, Entry> m_entries;
    uint32_t m_next = 0;
};

}
