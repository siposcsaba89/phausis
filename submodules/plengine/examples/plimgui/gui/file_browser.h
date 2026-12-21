#pragma once
#include <plutils/file_utils.h>
#include <raw_light/raw_light.h>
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
    void setCurrentDirectory(const std::string & path);
    std::string getCurrentDirectory() const;
    std::string getSelectedFilePath() const;
    std::shared_ptr<rl::RawFileLoader> update();
    /// frees all GL textures; call while the GL context is still current
    void releaseGL();
private:
    void updateCurrentLists();
    void updatePreviewImages(float scroll_pos_y,
        float region_width,
        float region_height,
        int img_per_row);
private:
    plu::FilePath m_current_path;
    std::string m_selected_file_name;
    std::vector<plu::FilePath> m_current_dirs;
    
    struct PrevImg
    {
        float size_x = 0;
        float size_y = 0;
        float pos_x = 0.0f;
        float pos_y = 0.0f;
        int tex_id = -1;
        plu::FilePath path;
        bool visible = false;
        bool unreadable = false; // loader failed to parse/read the file
        std::shared_ptr<rl::RawFileLoader> loader;

        PrevImg() = default;
        // the GL texture has a single owner: copying is disabled, moving transfers it
        PrevImg(const PrevImg &) = delete;
        PrevImg & operator = (const PrevImg &) = delete;
        PrevImg(PrevImg && o) noexcept;
        PrevImg & operator = (PrevImg && o) noexcept;
        ~PrevImg();
        void releaseTexture(); // deletes the texture once and zeroes the id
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