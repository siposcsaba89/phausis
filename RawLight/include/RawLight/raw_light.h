#pragma once
#include <vector>
#include <inttypes.h>
#include <fstream>
#include <memory>
#include <CVLight/cv_light.h>
class dng_negative;

namespace rl
{


    enum LightSource
    {
        LIGHT_SOURCE_Unknown = 0,
        LIGHT_SOURCE_Daylight = 1,
        LIGHT_SOURCE_Fluorescent = 2,
        LIGHT_SOURCE_Tungsten = 3,
        LIGHT_SOURCE_Flash = 4,
        LIGHT_SOURCE_FineWeather = 9,
        LIGHT_SOURCE_CloudyWeather = 10,
        LIGHT_SOURCE_Shade = 11,
        LIGHT_SOURCE_DaylightFluorescent = 12,		// D  5700 - 7100K
        LIGHT_SOURCE_DayWhiteFluorescent = 13,		// N  4600 - 5500K
        LIGHT_SOURCE_CoolWhiteFluorescent = 14,		// W  3800 - 4500K
        LIGHT_SOURCE_WhiteFluorescent = 15,		// WW 3250 - 3800K
        LIGHT_SOURCE_WarmWhiteFluorescent = 16,		// L  2600 - 3250K
        LIGHT_SOURCE_StandardLightA = 17,
        LIGHT_SOURCE_StandardLightB = 18,
        LIGHT_SOURCE_StandardLightC = 19,
        LIGHT_SOURCE_D55 = 20,
        LIGHT_SOURCE_D65 = 21,
        LIGHT_SOURCE_D75 = 22,
        LIGHT_SOURCE_D50 = 23,
        LIGHT_SOURCE_ISOStudioTungsten = 24,

        lsOther = 255

    };

    float illuminantToTemperature(uint32_t illuminant);

    struct ExifInfo
    {
        std::string camera_name;
        std::string lens_name;
        
    };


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

    struct CameraProfile
    {
        std::vector<Eigen::Matrix3f> T_CM; /// color matrices
        std::vector<Eigen::Matrix3f> T_CC; /// calibration matrices
        std::vector<Eigen::Matrix3f> T_RM; /// reduction matrices
        std::vector<Eigen::Matrix3f> T_FM; /// forward matrices
        Eigen::Matrix3f T_AB; /// diag(Analog Balance)
        std::vector<uint32_t> calibration_illuminant;
    };

    struct RawImage
    {
        cvl::MosaicInfo mosaic_info;
        ExifInfo exif_info;
        const uint8_t * img_data = nullptr;
        cvl::Rect2i bounds;

        std::vector<CameraProfile> camera_profiles;


        cvl::LinearizationInfo linearization_info;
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
        const RawImage & getRawImage() const;
        ~RawFileLoader();
    private:
        RawFileLoaderStatus m_status = STATUS_OK;
        std::unique_ptr<dng_negative> m_dng_negative;
        RawImage m_raw_image;
    };
}