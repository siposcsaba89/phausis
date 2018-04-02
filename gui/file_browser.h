#pragma once
#include <CVLight/file_utils.h>
#include <RawLight/raw_light.h>
#include <memory>

namespace pl
{
namespace gui
{
class FileBrowser
{
public:
    FileBrowser();
    FileBrowser(const FileBrowser &) = delete;
    FileBrowser & operator = (const FileBrowser &) = delete;
    ~FileBrowser();
    std::shared_ptr<rl::RawFileLoader> update();
private:
    void updateCurrentLists();
    void updatePreviewImages(float scroll_pos_y,
        float region_width,
        float region_height,
        int img_per_row);
private:
    cvl::FilePath m_current_path;
    std::vector<cvl::FilePath> m_current_dirs;
    
    struct PrevImg
    {
        float size_x = 0;
        float size_y = 0;
        float pos_x = 0.0f;
        float pos_y = 0.0f;
        int tex_id = -1;
        cvl::FilePath path;
        bool visible = false;
        std::shared_ptr<rl::RawFileLoader> loader;
        ~PrevImg();
    };

    struct ImgRow
    {
        std::vector<PrevImg> prev_imgs;
        float row_height = 0;
    };

    int m_img_per_row = 4;
    float m_prev_spacing_x = 2.0f;
    float m_prev_spacing_y = 2.0f;
    std::vector<ImgRow> m_current_files;

    PrevImg m_selected;
};
}
}