#include "zip_file.h"

#include <chrono>
#include <concepts>
#include <limits>
#include <span>
#include <optional>
#include <core/local_time.h>
#include <zlib.h>

namespace common
{
namespace
{
constexpr uint32_t ENTRY = 0x04034b50, LISTED_ENTRY = 0x02014b50, END = 0x06054b50;
constexpr uint16_t VERSION = 20, UTF8_NAMES = 0x800, STORED = 0, DEFLATED = 8;

void addNumber(std::string & data, std::unsigned_integral auto value)
{
    for (size_t i = 0; i < sizeof(value); ++i)
        data += char(value >> (8 * i) & 0xff);
}

void appendTime(std::string & data)
{
    const auto now = core::localNow();
    const auto day = std::chrono::floor<std::chrono::days>(now);
    const std::chrono::year_month_day date(day);
    const std::chrono::hh_mm_ss time(now - day);
    addNumber(data, uint16_t(time.hours().count() << 11 | time.minutes().count() << 5 | time.seconds().count() / 2));
    addNumber(data, uint16_t((int(date.year()) - 1980) << 9 | unsigned(date.month()) << 5 | unsigned(date.day())));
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

ZipFile::ZipFile(const model::SaveFile & save, const std::filesystem::path & file) : m_file(save(file, model::ExistingFile::Keep))
{
}

void ZipFile::append(std::string_view data)
{
    if (!m_file)
        return;
    if (const auto written = (*m_file)->append(std::as_bytes(std::span(data))); !written)
        m_file = std::unexpected(written.error());
}

void ZipFile::add(const std::string & name, std::string_view content)
{
    if (m_size + content.size() > std::numeric_limits<uint32_t>::max() / 2)
    {
        m_file = std::unexpected(model::Error{model::ErrorCode::Unsupported, "the ZIP file would be too large"});
        return;
    }
    const std::optional<std::string> compressed = deflated(content);
    const std::string_view data = compressed ? std::string_view(*compressed) : content;
    Entry entry{.name = name, .start = uint32_t(m_size)};
    addNumber(entry.header, VERSION);
    addNumber(entry.header, UTF8_NAMES);
    addNumber(entry.header, compressed ? DEFLATED : STORED);
    appendTime(entry.header);
    addNumber(entry.header, uint32_t(crc32(0, reinterpret_cast<const Bytef *>(content.data()), uInt(content.size()))));
    addNumber(entry.header, uint32_t(data.size()));
    addNumber(entry.header, uint32_t(content.size()));
    addNumber(entry.header, uint16_t(name.size()));
    addNumber(entry.header, uint16_t(0)); // no extra data
    std::string start;
    addNumber(start, ENTRY);
    start += entry.header + name;
    append(start);
    append(data);
    m_size += start.size() + data.size();
    m_entries.push_back(std::move(entry));
}

model::Result<void> ZipFile::finish()
{
    std::string list;
    for (const Entry & entry : m_entries)
    {
        addNumber(list, LISTED_ENTRY);
        addNumber(list, VERSION);
        list += entry.header;
        list.append(10, '\0'); // no comment, the first disk, no attributes
        addNumber(list, entry.start);
        list += entry.name;
    }
    const size_t size = list.size();
    addNumber(list, END);
    addNumber(list, uint32_t(0)); // the first disk
    addNumber(list, uint16_t(m_entries.size()));
    addNumber(list, uint16_t(m_entries.size()));
    addNumber(list, uint32_t(size));
    addNumber(list, uint32_t(m_size));
    addNumber(list, uint16_t(0)); // no comment
    append(list);
    return m_file ? (*m_file)->finish() : std::unexpected(m_file.error());
}
}
