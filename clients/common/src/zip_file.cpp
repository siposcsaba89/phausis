#include "zip_file.h"

#include <chrono>
#include <concepts>
#include <limits>
#include <optional>
#include <core/file_system.h>
#include <zlib.h>

namespace common
{
namespace
{
constexpr uint32_t ENTRY = 0x04034b50, LISTED_ENTRY = 0x02014b50, END = 0x06054b50;
constexpr uint16_t VERSION = 20, UTF8_NAMES = 0x800, STORED = 0, DEFLATED = 8;

void append(std::string & data, std::unsigned_integral auto value)
{
    for (size_t i = 0; i < sizeof(value); ++i)
        data += char(value >> (8 * i) & 0xff);
}

void appendTime(std::string & data)
{
    const auto now = std::chrono::current_zone()->to_local(std::chrono::system_clock::now());
    const auto day = std::chrono::floor<std::chrono::days>(now);
    const std::chrono::year_month_day date(day);
    const std::chrono::hh_mm_ss time(now - day);
    append(data, uint16_t(time.hours().count() << 11 | time.minutes().count() << 5 | time.seconds().count() / 2));
    append(data, uint16_t((int(date.year()) - 1980) << 9 | unsigned(date.month()) << 5 | unsigned(date.day())));
}

/// Empty when it does not get smaller, as with photos.
std::optional<std::string> deflated(std::string_view content)
{
    z_stream stream{};
    if (deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return std::nullopt;
    std::string result(content.size(), '\0');
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(content.data()));
    stream.avail_in = uInt(content.size());
    stream.next_out = reinterpret_cast<Bytef *>(result.data());
    stream.avail_out = uInt(result.size());
    const bool is_complete = deflate(&stream, Z_FINISH) == Z_STREAM_END;
    result.resize(stream.total_out);
    deflateEnd(&stream);
    return is_complete ? std::optional(std::move(result)) : std::nullopt;
}
}

ZipFile::ZipFile(const std::filesystem::path & file) : m_path(file), m_stream(file, std::ios::binary | std::ios::noreplace)
{
}

void ZipFile::add(const std::string & name, std::string_view content)
{
    if (m_size + content.size() > std::numeric_limits<uint32_t>::max() / 2)
        return m_stream.setstate(std::ios::failbit);
    const std::optional<std::string> compressed = deflated(content);
    const std::string_view data = compressed ? std::string_view(*compressed) : content;
    Entry entry{.name = name, .start = uint32_t(m_size)};
    append(entry.header, VERSION);
    append(entry.header, UTF8_NAMES);
    append(entry.header, compressed ? DEFLATED : STORED);
    appendTime(entry.header);
    append(entry.header, uint32_t(crc32(0, reinterpret_cast<const Bytef *>(content.data()), uInt(content.size()))));
    append(entry.header, uint32_t(data.size()));
    append(entry.header, uint32_t(content.size()));
    append(entry.header, uint16_t(name.size()));
    append(entry.header, uint16_t(0)); // no extra data
    std::string start;
    append(start, ENTRY);
    start += entry.header + name;
    m_stream << start << data;
    m_size += start.size() + data.size();
    m_entries.push_back(std::move(entry));
}

model::Result<void> ZipFile::finish()
{
    std::string list;
    for (const Entry & entry : m_entries)
    {
        append(list, LISTED_ENTRY);
        append(list, VERSION);
        list += entry.header;
        list.append(10, '\0'); // no comment, the first disk, no attributes
        append(list, entry.start);
        list += entry.name;
    }
    const size_t size = list.size();
    append(list, END);
    append(list, uint32_t(0)); // the first disk
    append(list, uint16_t(m_entries.size()));
    append(list, uint16_t(m_entries.size()));
    append(list, uint32_t(size));
    append(list, uint32_t(m_size));
    append(list, uint16_t(0)); // no comment
    const bool is_new = m_stream.is_open();
    m_stream << list;
    m_stream.close();
    if (m_stream)
        return {};
    std::error_code ignored;
    if (is_new)
        std::filesystem::remove(m_path, ignored);
    return std::unexpected(model::Error{model::ErrorCode::IoFailure, core::toUtf8(m_path) + " could not be written"});
}
}
