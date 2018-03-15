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
        //~CameraProfile() {};
        CameraProfile() {};
        std::vector<Eigen::Matrix3f> T_CM; /// color matrices
        std::vector<Eigen::Matrix3f> T_CC; /// calibration matrices
        std::vector<Eigen::Matrix3f> T_RM; /// reduction matrices
        std::vector<Eigen::Matrix3f> T_FM; /// forward matrices
        Eigen::Matrix3f T_AB; /// diag(Analog Balance)
        std::vector<float> calibration_temperatures;
        Eigen::Vector2f default_xy_white_point;


        ///calculated values
        Eigen::Matrix3f T_CM_I; /// interpolated color matrix
        Eigen::Matrix3f T_CC_I; /// interpolated camera calib matrix
        Eigen::Matrix3f T_RM_I; /// interpolated reduction matrix
        Eigen::Matrix3f T_FM_I; /// interpolated forward matrix
        Eigen::Vector3f cameraWhite;
        Eigen::Matrix3f T_Cam_PCS;
        Eigen::Matrix3f T_PCS_Cam;

        Eigen::Matrix3f T_RGB_Cam;
        Eigen::Matrix3f T_Final_RGB;
        struct HueSatMap
        {
#pragma pack(push, 4)
            struct HSBModify
            {
                float hue_shift = 0.0f;
                float sat_scale = 0.0f;
                float val_scale = 0.0f;
                float tmp_val;
            };
#pragma pack(pop)
            uint32_t hue_divisions;
            uint32_t sat_divisions;
            uint32_t val_divisions;

            uint32_t hue_step;
            uint32_t val_step;

            std::vector<HSBModify> deltas;
            //~HueSatMap() {}

        }; // interpolated hue, saturation, value map
        napalm::Img * d_hue_sat_map_correction = nullptr;
        napalm::Img * d_look_table = nullptr;
        std::shared_ptr<HueSatMap> look_table;
        HueSatMap hue_sat_map_I;

        float exposure; /// param
        float calc_exposure; /// param
        float shadows; /// params
        float stage3_gain;
        float shadow_scale;
        float total_baseline_exposure;
        float white;
        float black;


        //tone curv
        napalm::Img * d_tone_mapping_table = nullptr;
        int32_t tone_mapping_table_size;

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
        RawFileLoader();
        void open(const std::string & raw_file, napalm::Context * ctx);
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