#include <zip_reader.h>

#include <algorithm>
#include <zlib.h>

namespace common
{
namespace
{
constexpr uint32_t ENTRY = 0x04034b50, LISTED_ENTRY = 0x02014b50, END = 0x06054b50, NOT_HERE = 0xffffffff;
constexpr size_t ENTRY_SIZE = 30, LISTED_SIZE = 46, END_SIZE = 22, LONGEST_COMMENT = 0xffff;
constexpr uint16_t ENCRYPTED = 1, STORED = 0, DEFLATED = 8;
constexpr uint32_t UNIX_TYPE = 0xf0000000, UNIX_LINK = 0xa0000000;

std::unexpected<model::Error> damaged(const char * reason)
{
    return std::unexpected(model::Error{model::ErrorCode::Corrupt, std::string("the ZIP file cannot be read: ") + reason});
}

template <typename T>
T numberAt(std::string_view data, size_t at)
{
    T value = 0;
    for (size_t i = 0; i < sizeof(T); ++i)
        value |= T(T(static_cast<unsigned char>(data[at + i])) << (8 * i));
    return value;
}

bool hasRoom(std::string_view data, uint64_t at, uint64_t size)
{
    return at <= data.size() && size <= data.size() - at;
}

size_t findEnd(std::string_view zip)
{
    if (zip.size() < END_SIZE)
        return zip.npos;
    const size_t last = zip.size() - END_SIZE;
    for (size_t at = last + 1; at-- > last - std::min(last, LONGEST_COMMENT);)
        if (numberAt<uint32_t>(zip, at) == END && at + END_SIZE + numberAt<uint16_t>(zip, at + 20) == zip.size())
            return at;
    return zip.npos;
}

bool inflate(std::string_view packed, std::string & content)
{
    z_stream stream{};
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
        return false;
    char nothing = 0;
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(packed.data()));
    stream.avail_in = uInt(packed.size());
    stream.next_out = reinterpret_cast<Bytef *>(content.empty() ? &nothing : content.data());
    stream.avail_out = uInt(content.size());
    const bool is_complete = ::inflate(&stream, Z_FINISH) == Z_STREAM_END && stream.total_out == content.size();
    inflateEnd(&stream);
    return is_complete;
}
}

model::Result<std::vector<ZipEntry>> listZip(std::string_view zip, size_t most_entries)
{
    const size_t end = findEnd(zip);
    if (end == zip.npos)
        return damaged("it has no end");
    const size_t count = numberAt<uint16_t>(zip, end + 10);
    if (numberAt<uint32_t>(zip, end + 4) != 0 || numberAt<uint16_t>(zip, end + 8) != count)
        return damaged("it has several disks");
    if (count > most_entries)
        return damaged("it has too many entries");
    const uint64_t list_size = numberAt<uint32_t>(zip, end + 12), list_start = numberAt<uint32_t>(zip, end + 16);
    if (!hasRoom(zip.substr(0, end), list_start, list_size))
        return damaged("its list is damaged");
    const std::string_view list = zip.substr(list_start, list_size);

    std::vector<ZipEntry> entries;
    size_t at = 0;
    for (size_t i = 0; i < count; ++i)
    {
        if (!hasRoom(list, at, LISTED_SIZE) || numberAt<uint32_t>(list, at) != LISTED_ENTRY)
            return damaged("its list is damaged");
        const auto flags = numberAt<uint16_t>(list, at + 8), method = numberAt<uint16_t>(list, at + 10);
        const size_t name_size = numberAt<uint16_t>(list, at + 28);
        const size_t whole = LISTED_SIZE + name_size + numberAt<uint16_t>(list, at + 30) + numberAt<uint16_t>(list, at + 32);
        if (!hasRoom(list, at, whole))
            return damaged("its list is damaged");
        if (flags & ENCRYPTED || (method != STORED && method != DEFLATED))
            return damaged("an entry has a password or an unknown compression");
        if ((numberAt<uint32_t>(list, at + 38) & UNIX_TYPE) == UNIX_LINK)
            return damaged("an entry is a link");
        const ZipEntry entry{.name = std::string(list.substr(at + LISTED_SIZE, name_size)),
            .header_start = numberAt<uint32_t>(list, at + 42),
            .packed_size = numberAt<uint32_t>(list, at + 20),
            .size = numberAt<uint32_t>(list, at + 24),
            .checksum = numberAt<uint32_t>(list, at + 16),
            .is_deflated = method == DEFLATED};
        if (entry.header_start == NOT_HERE || entry.packed_size == NOT_HERE || entry.size == NOT_HERE)
            return damaged("an entry is too large");
        entries.push_back(entry);
        at += whole;
    }
    if (at != list.size())
        return damaged("its list is damaged");
    return entries;
}

model::Result<std::string> unpack(std::string_view zip, const ZipEntry & entry)
{
    if (!hasRoom(zip, entry.header_start, ENTRY_SIZE) || numberAt<uint32_t>(zip, entry.header_start) != ENTRY)
        return damaged("an entry is missing");
    const size_t name_size = numberAt<uint16_t>(zip, entry.header_start + 26);
    const uint64_t start = uint64_t(entry.header_start) + ENTRY_SIZE + name_size + numberAt<uint16_t>(zip, entry.header_start + 28);
    if (!hasRoom(zip, start, entry.packed_size) || zip.substr(entry.header_start + ENTRY_SIZE, name_size) != entry.name)
        return damaged("an entry is damaged");
    const std::string_view packed = zip.substr(start, entry.packed_size);
    if (!entry.is_deflated && entry.packed_size != entry.size)
        return damaged("an entry is damaged");
    std::string content = entry.is_deflated ? std::string(entry.size, '\0') : std::string(packed);
    if (entry.is_deflated && !inflate(packed, content))
        return damaged("an entry is damaged");
    if (crc32(0, reinterpret_cast<const Bytef *>(content.data()), uInt(content.size())) != entry.checksum)
        return damaged("an entry is damaged");
    return content;
}
}
