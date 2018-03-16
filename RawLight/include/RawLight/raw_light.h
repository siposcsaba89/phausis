#pragma once
#include <vector>
#include <inttypes.h>
#include <fstream>
#include <memory>
#include <CVLight/cv_light.h>
class dng_negative;

namespace rl
{
 
    enum RawFileLoaderStatus
    {
        STATUS_OK = 0,
        STATUS_FAILED_TO_OPEN = 1,
        STATUS_BAD_FORMAT = 2,
    };

    enum ByteOrder : int32_t
    {
        BYTE_ORDER_LITTLE_ENDIAN = 18761,
        BYTE_ORDER_BIG_ENDIAN = 0
    };

    struct RawImage
    {
        void setCameraNeutral(const Eigen::Vector3f & cam_neutral);

        cvl::MosaicInfo mosaic_info;
        cvl::ExifInfo exif_info;
        const uint8_t * img_data = nullptr;
        cvl::Rect2i bounds;

        std::vector<cvl::CameraProfile> camera_profiles;

        Eigen::Vector3f camera_neutral;
        bool has_cam_neutral = false;

        float stage3_gain;
        float shadow_scale;

        cvl::LinearizationInfo linearization_info;
        std::string fname;
    };

    class RawFileLoader
    {
    public:
        RawFileLoader();
        void open(const std::string & raw_file, napalm::Context * ctx);
        void close();
        void readExif(cvl::ExifInfo & exif_info);
        void readRaw(char * data); /// memory must be allocated, data size can be found in ExifInfo
        void readJpeg(char * data); /// memory must be allocated, data size can be found in ExifInfo
        void readRaw(std::vector<uint8_t> & data);
        void readJpeg(std::vector<uint8_t> & data);
        const RawImage & getRawImage() const;
        ~RawFileLoader();
    private:
        RawFileLoaderStatus m_status = STATUS_OK;
        std::unique_ptr<dng_negative> m_dng_negative;
        RawImage m_raw_image;
    };
}