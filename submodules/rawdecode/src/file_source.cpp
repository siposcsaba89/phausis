#include <rawdecode/file_source.h>

#include <fstream>

namespace rawdecode
{

namespace
{
class FileSource : public Source
{
public:
    explicit FileSource(const std::filesystem::path & path) : m_stream(path, std::ios::binary | std::ios::ate),
        m_size(m_stream ? std::streamoff(m_stream.tellg()) : -1)
    {
    }
    bool isOpen() const { return m_size >= 0; }
    uint64_t size() const override { return uint64_t(m_size); }
    bool read(uint64_t offset, std::span<uint8_t> out) override
    {
        m_stream.clear();
        m_stream.seekg(std::streamoff(offset));
        return bool(m_stream.read(reinterpret_cast<char *>(out.data()), std::streamsize(out.size())));
    }

private:
    std::ifstream m_stream;
    std::streamoff m_size;
};
}

std::unique_ptr<Source> openSource(const std::filesystem::path & path)
{
    auto source = std::make_unique<FileSource>(path);
    if (!source->isOpen())
        return nullptr;
    return source;
}

}
