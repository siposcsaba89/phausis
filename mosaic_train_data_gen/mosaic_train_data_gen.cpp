#include <opencv2/opencv.hpp>
#include <plutils/file_utils.h>
#include <stack>
#include <rawio/photo_files.h>
#include <CVLight/cv_light.h>
#include <CVLight/rgb_linearize.h>
#include <iostream>

int main(int argc, const char * argv[])
{
    std::string keys = 
        "{folder f| ./ | Image folder to create train data from}"
        "{r recursive| false | Search in subdirs also}"
        "{o output_dir | ./ | Output directory}"
        ;
#ifdef DATA_COLLECTION_ENABLED
    cv::CommandLineParser parser(argc, argv, keys);

    const plu::FilePath path = parser.get<std::string>("f");
    const plu::FilePath path_out = parser.get<std::string>("o");
    const bool recursive_search = parser.get<bool>("r");

    auto subdirs = path.getChildDirs("*");
    auto dngs = path.getChildFiles("*.dng");
    std::vector<plu::FilePath> files_to_gen;
    files_to_gen.insert(files_to_gen.begin(),dngs.begin(), dngs.end());
    std::stack<plu::FilePath> directors_to_search;
    for (auto & fp : subdirs)
        directors_to_search.push(fp);
    if (recursive_search)
    {
        while (!directors_to_search.empty())
        {
            plu::FilePath fp = directors_to_search.top();
            directors_to_search.pop();
            auto subdirs = fp.getChildDirs("*");
            for (auto & fp : subdirs)
                directors_to_search.push(fp);

            auto dngs = fp.getChildFiles("*.dng");
            files_to_gen.insert(files_to_gen.begin(), dngs.begin(), dngs.end());

        }
    }

    //init context
    auto * platforms_and_devices = napalm::getPlatformAndDeviceInfo("OpenCL");
    {
        napalm::PlatformAndDeviceInfo &other = *platforms_and_devices;
        for (int32_t i = 0; i < other.num_platforms; ++i)
        {
            std::cout << other.platforms[i] << std::endl;
            for (int32_t j = 0; j < other.num_devices[i]; ++j)
            {
                std::cout << "\t" << other.device_names[i][j] << std::endl;
            }
        }
        delete platforms_and_devices;
    }

    auto ctx = napalm::createContext("OpenCL", 0, 0, 5);
    if (!ctx)
    {
        std::cerr << "Error: cannot create OpenCL context" << std::endl;
        return 1;
    }


    std::unique_ptr<cvl::RGBLinearize> m_linearize;
    m_linearize.reset(new cvl::RGBLinearize(*ctx));
    rawio::PhotoFiles photos;
    //convert files
    std::unique_ptr<napalm::Buffer> d_lut; //optional lookup table
    std::unique_ptr<napalm::Img> d_raw_img;
    std::unique_ptr<napalm::Img> rgba_img_demosaiced;
    std::unique_ptr<napalm::Img> d_raw_img_linearized;
    std::unique_ptr<napalm::Buffer> d_bayer_pattern_matrix;
    
    for (auto & fp : files_to_gen)
    {
        const auto info = photos.readInfo({fp.getPath()});
        const auto samples = photos.readSensorData({fp.getPath()});
        if (!info || !samples)
        {
            std::cerr << "Warning: " << (info ? samples.error() : info.error()).message << ", skipping" << std::endl;
            continue;
        }
        const auto & raw_img = info->sensor;
        auto & lin_info = raw_img.linearization;
        auto & mos_info = raw_img.mosaic;
        
        if (!lin_info.linearization_table.empty())
        {
            if (!d_lut)
            {
                d_lut.reset(
                    ctx->createBuffer(
                        lin_info.linearization_table.size() * 2,
                        napalm::MEM_FLAG_READ_ONLY,
                        (void*)lin_info.linearization_table.data())
                );
            }
            else
            {
                d_lut->write((void*)lin_info.linearization_table.data());
            }
        }
        else
        {
            d_lut.reset();
        }

        if (!mos_info.color_table.empty() && !d_bayer_pattern_matrix)
        {
            d_bayer_pattern_matrix.reset(ctx->createBuffer(
                mos_info.color_table.table_data.size(),
                napalm::MEM_FLAG_READ_ONLY | napalm::MEM_FLAG_USE_HOST_PTR,
                (void*)mos_info.color_table.data()));
        }
        else
        {
            d_bayer_pattern_matrix.reset();
        }

        if (!d_raw_img_linearized)
        {
            d_raw_img_linearized.reset(ctx->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
                    cvl::toNapalm(mos_info.data_format)),
                napalm::ImgRegion(lin_info.active_area.w,
                    lin_info.active_area.h),
                napalm::MEM_FLAG_READ_WRITE));
        }

        auto new_img_size = napalm::ImgRegion(raw_img.size.width, raw_img.size.height);
        auto new_img_format = napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
            cvl::toNapalm(mos_info.data_format));

        if (!d_raw_img || d_raw_img->img_size != new_img_size ||
            d_raw_img->format != new_img_format)
        {
            d_raw_img.reset(ctx->createImg(
                new_img_format,
                new_img_size,
                napalm::MEM_FLAG_READ_WRITE));

        }
        d_raw_img->write(samples->data(), napalm::SYNC_MODE_BLOCKING);


        if (!rgba_img_demosaiced)
        {
            rgba_img_demosaiced.reset(ctx->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
                    cvl::toNapalm(mos_info.data_format)),
                napalm::ImgRegion(lin_info.active_area.w,
                    lin_info.active_area.h),
                napalm::MEM_FLAG_READ_WRITE));
        }

        m_linearize->m_next_data_name = path_out.getPath() +  fp.getNameOnly();
        m_linearize->operator()(
            d_raw_img.get(),
            d_raw_img_linearized.get(),
            lin_info,
            d_lut.get(),
            rgba_img_demosaiced.get(),
            mos_info,
            cvl::DEMOSAIC_METHOD_DFPD,
            d_bayer_pattern_matrix.get(),
            0);
    }
    m_linearize.reset();
    d_lut.reset(); //optional lookup table
    d_raw_img.reset();
    rgba_img_demosaiced.reset();
    d_raw_img_linearized.reset();
    d_bayer_pattern_matrix.reset();
    napalm::destroyContext(ctx);
#else
    std::cout << "Please define DATA_COLLECTION_ENABLED first!" << std::endl;
#endif
}
