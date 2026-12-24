#include "reader.h"

#include <algorithm>
#include <cstring>

namespace rawdecode
{

namespace
{
const uint32_t MAX_VALUE_COUNT = 1u << 16;

size_t typeSize(uint16_t type)
{
    static const uint8_t sizes[] = {0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8, 4, 8, 4};
    return type < sizeof(sizes) ? sizes[type] : 0;
}

std::string tagName(uint16_t tag)
{
    static const char digits[] = "0123456789ABCDEF";
    std::string name = "tag 0x";
    for (int shift = 12; shift >= 0; shift -= 4)
        name += digits[tag >> shift & 15];
    return name;
}
}

std::vector<uint8_t> Reader::read(uint64_t offset, uint64_t count)
{
    if (offset > size() || count > size() - offset)
        throw Error(Status::Corrupt, "data lies outside the file");
    std::vector<uint8_t> data(static_cast<size_t>(count));
    if (count)
        readInto(offset, data.size(), data.data());
    return data;
}

FileReader::FileReader(const std::filesystem::path & path) : m_stream(path, std::ios::binary | std::ios::ate)
{
    const std::streamoff size = m_stream ? std::streamoff(m_stream.tellg()) : -1;
    if (size < 0)
        throw Error(Status::OpenFailed, "cannot open the file");
    m_size = uint64_t(size);
}

void FileReader::readInto(uint64_t offset, size_t count, uint8_t * out)
{
    m_stream.clear();
    m_stream.seekg(std::streamoff(offset));
    if (!m_stream.read(reinterpret_cast<char *>(out), std::streamsize(count)))
        throw Error(Status::ReadFailed, "cannot read the file");
}

void MemoryReader::readInto(uint64_t offset, size_t count, uint8_t * out)
{
    std::memcpy(out, m_data.data() + offset, count);
}

Ifd::Ifd(Reader & reader, uint64_t offset, int64_t base, ByteOrder order) : m_reader(reader), m_order(order)
{
    const size_t count = u16(reader.read(offset, 2).data(), order);
    const std::vector<uint8_t> table = reader.read(offset + 2, count * 12);
    for (size_t i = 0; i < count; ++i)
    {
        const uint8_t * p = table.data() + i * 12;
        Entry e;
        e.type = u16(p + 2, order);
        e.count = u32(p + 4, order);
        const bool is_inline = uint64_t(e.count) * typeSize(e.type) <= 4;
        e.offset = is_inline ? offset + 2 + i * 12 + 8 : uint64_t(base + int64_t(u32(p + 8, order)));
        m_entries[u16(p, order)] = e;
    }
    const uint64_t end = offset + 2 + count * 12;
    if (end + 4 <= reader.size())
        m_next = u32(reader.read(end, 4).data(), order);
}

Ifd Ifd::atHeader(Reader & reader, uint64_t header)
{
    const std::vector<uint8_t> start = reader.read(header, 8);
    if (start[0] != start[1] || (start[0] != 'I' && start[0] != 'M'))
        throw Error(Status::Corrupt, "invalid TIFF header");
    const ByteOrder order = start[0] == 'I' ? ByteOrder::Little : ByteOrder::Big;
    return Ifd(reader, header + u32(&start[4], order), int64_t(header), order);
}

const Ifd::Entry & Ifd::entry(uint16_t tag) const
{
    const auto it = m_entries.find(tag);
    if (it == m_entries.end())
        throw Error(Status::Unsupported, "missing " + tagName(tag));
    return it->second;
}

std::vector<int64_t> Ifd::values(uint16_t tag, size_t min_count) const
{
    const Entry & e = entry(tag);
    const size_t size = typeSize(e.type);
    const bool is_integer = e.type != 5 && e.type != 10 && e.type != 11 && e.type != 12;
    if (!size || !is_integer || e.count < min_count || e.count == 0 || e.count > MAX_VALUE_COUNT)
        throw Error(Status::Corrupt, "unexpected type or count in " + tagName(tag));
    const std::vector<uint8_t> data = m_reader.read(e.offset, uint64_t(e.count) * size);
    std::vector<int64_t> out(e.count);
    for (size_t i = 0; i < out.size(); ++i)
    {
        const uint8_t * p = data.data() + i * size;
        switch (e.type)
        {
        case 6: out[i] = int8_t(*p); break;
        case 8: out[i] = int16_t(u16(p, m_order)); break;
        case 9: out[i] = int32_t(u32(p, m_order)); break;
        default: out[i] = size == 1 ? *p : size == 2 ? u16(p, m_order) : u32(p, m_order);
        }
    }
    return out;
}

std::string Ifd::text(uint16_t tag) const
{
    if (!has(tag))
        return std::string();
    const std::vector<uint8_t> data = bytes(tag, 0);
    std::string s(data.begin(), std::find(data.begin(), data.end(), uint8_t(0)));
    s.erase(s.find_last_not_of(' ') + 1);
    return s;
}

std::vector<double> Ifd::fractions(uint16_t tag, size_t count) const
{
    const Entry & e = entry(tag);
    if (e.type != 5 || e.count < count)
        throw Error(Status::Corrupt, "unexpected type or count in " + tagName(tag));
    const std::vector<uint8_t> data = m_reader.read(e.offset, count * 8);
    std::vector<double> out(count);
    for (size_t i = 0; i < count; ++i)
    {
        const uint32_t denominator = u32(&data[i * 8 + 4], m_order);
        if (denominator == 0)
            throw Error(Status::Corrupt, "division by zero in " + tagName(tag));
        out[i] = double(u32(&data[i * 8], m_order)) / denominator;
    }
    return out;
}

uint64_t Ifd::dataOffset(uint16_t tag) const
{
    return entry(tag).offset;
}

std::vector<uint8_t> Ifd::bytes(uint16_t tag, size_t min_count) const
{
    const Entry & e = entry(tag);
    if (typeSize(e.type) != 1 || e.count < min_count || e.count > MAX_VALUE_COUNT)
        throw Error(Status::Corrupt, "unexpected type or count in " + tagName(tag));
    return m_reader.read(e.offset, e.count);
}

}
