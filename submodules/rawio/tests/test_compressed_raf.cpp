#include <rawdecode/file_source.h>
#include <zlib.h>
#include "photo_builder.h"

/// The checksums are those of the samples that LibRaw 0.22.2 reads from the same files.
TEST(CompressedRaf, GivesTheKnownSamples)
{
    struct Kind
    {
        bool is_lossy, is_xtrans;
        uint32_t checksum;
    };
    TemporaryFolder folder;
    for (const Kind & kind : {Kind{false, false, 2027172609}, Kind{true, false, 3063615177}, Kind{false, true, 271242513}, Kind{true, true, 2513071628}})
    {
        SCOPED_TRACE(testing::Message() << "lossy " << kind.is_lossy << ", X-Trans " << kind.is_xtrans);
        rawdecode::RawFile raw;
        std::vector<uint16_t> samples;
        ASSERT_EQ(raw.open(rawdecode::openSource(folder.write("a.RAF", makeCompressedRaf(kind.is_lossy, kind.is_xtrans)))), rawdecode::Status::Ok) << raw.message();
        ASSERT_EQ(raw.decode(samples), rawdecode::Status::Ok) << raw.message();
        ASSERT_EQ(samples.size(), size_t(COMPRESSED_RAF_SIZE.width) * COMPRESSED_RAF_SIZE.height);
        EXPECT_EQ(crc32(0, reinterpret_cast<const Bytef *>(samples.data()), uInt(samples.size() * sizeof(uint16_t))), kind.checksum);
    }
}
