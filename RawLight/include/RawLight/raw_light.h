#pragma once
#include <vector>
#include <inttypes.h>

namespace rl
{
    struct ExifInfo
    {

    };

    class RawFileLoader
    {
    public:
        RawFileLoader(const std::string & raw_file = "");
        void open(const std::string & raw_file);
        void close();
        void readExif(ExifInfo & exif_info);
        void readRaw(char * data); /// memory must be allocated, data size can be found in ExifInfo
        void readJpeg(char * data); /// memory must be allocated, data size can be found in ExifInfo
        void readRaw(std::vector<uint8_t> & data);
        void readJpeg(std::vector<uint8_t> & data);
        ~RawFileLoader();
    private:

    };
}