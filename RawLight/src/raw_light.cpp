#include "..\include\RawLight\raw_light.h"


extern int main2(int argc, const char **argv);

namespace rl
{
RawFileLoader::RawFileLoader(const std::string & raw_file)
{
    std::vector<const char *> args
    {
        "dcraw.exe",
        "-v",
        "-i",
        raw_file.c_str()
    };

    main2(int(args.size()), args.data());
}
void RawFileLoader::open(const std::string & raw_file)
{
}
void RawFileLoader::close()
{
}
void RawFileLoader::readExif(ExifInfo & exif_info)
{
}
void RawFileLoader::readRaw(char * data)
{
}
void RawFileLoader::readJpeg(char * data)
{
}
void RawFileLoader::readRaw(std::vector<uint8_t>& data)
{
}
void RawFileLoader::readJpeg(std::vector<uint8_t>& data)
{
}
RawFileLoader::~RawFileLoader()
{
}
}
