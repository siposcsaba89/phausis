#include "file_browser.h"
#include <imgui/imgui.h>
#include <iostream>
#if HAVE_GLEW
#include <GL/glew.h>
#else
#include <GLES3/gl3.h>
#endif
#include <chrono>

namespace pl 
{
namespace gui 
{

FileBrowser::FileBrowser()
{
}

FileBrowser::~FileBrowser()
{
}

void FileBrowser::setCurrentDirectory(const std::string & path)
{
    m_current_path = path;
    updateCurrentLists();
}

std::string FileBrowser::getCurrentDirectory() const
{
    return m_current_path.getDirPath();
}

std::string FileBrowser::getSelectedFilePath() const
{
    return m_selected_file_name;
}

std::shared_ptr<rl::RawFileLoader> FileBrowser::update()
{
    std::shared_ptr<rl::RawFileLoader> ret;
    ImGui::Begin("FileBrowser");

    
    ImGui::Text(m_current_path.getPath().c_str());

    ImGui::BeginChild("Dirs", ImVec2(200,0), true, 
        ImGuiWindowFlags_HorizontalScrollbar);

    auto letters = plu::getRootFolders();

    if (letters.size() > 0)
    {
        static std::string current_item = m_current_path.getRootDir();
        std::string prev_item = current_item;
        if (ImGui::BeginCombo("", current_item.c_str()))
        {
            for (int n = 0; n < int(letters.size()); n++)
            {
                bool is_selected = (current_item == letters[n]); // You can store your selection however you want, outside or inside your objects
                if (ImGui::Selectable(letters[n].c_str(), is_selected))
                    current_item = letters[n];
                if (is_selected)
                {
                    ImGui::SetItemDefaultFocus();   // Set the initial focus when opening the combo (scrolling + for keyboard navigation support in the upcoming navigation branch)
                }
            }
            ImGui::EndCombo();
            if (prev_item != current_item)
            {
                m_current_path = current_item;
                updateCurrentLists();
            }
        }
        ImGui::Separator();
    }
    if (m_current_path.getParentDir() != "")
    {
        if (ImGui::Button(".."))
        {
            m_current_path = m_current_path.getParentDir();
            std::cout << m_current_path.getName() << std::endl;
            updateCurrentLists();
        }

    }
    for (auto & fp : m_current_dirs)
    {
        if (ImGui::Button(fp.getName().c_str()))
        {
            m_current_path = fp;
            std::cout << m_current_path.getName() << std::endl;
            updateCurrentLists();
            break;
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("Files", ImVec2(0, 0), true,
        ImGuiWindowFlags_HorizontalScrollbar);
    ImVec2 cr = ImGui::GetContentRegionAvail();
    updatePreviewImages(ImGui::GetScrollY(), cr.x, cr.y, m_img_per_row);
    
    if (m_current_files.size() > 0)
    {

        ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing,
            ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
            ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
            ImVec2(m_prev_spacing_x, m_prev_spacing_y));

        for (auto & fp : m_current_files)
        {
            for (auto & f : fp.prev_imgs)
            {
                //ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
                if (f.visible)
                {
                    if (ImGui::ImageButton(reinterpret_cast<ImTextureID>(size_t(f.tex_id)),
                        ImVec2(f.size_x, f.size_y),
                        ImVec2(0, 0),
                        ImVec2(1, 1)))
                    {
                        ret = f.loader;
                        m_selected_file_name = f.path.getPath();
                    }
                }
                else
                {
                    ImGui::Button(f.path.getName().c_str(),
                        ImVec2(f.size_x, f.size_y));
                }
                ImGui::SameLine();
            }
            ImGui::NewLine();
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleVar();
        ImGui::PopStyleVar();
    }
    else
    {
        ImGui::Text("There is no dng file in this folder...");
    }
    ImGui::EndChild();
    ImGui::End();
    return ret;
}

void FileBrowser::updateCurrentLists()
{
    m_current_dirs = m_current_path.getChildDirs("*");
    auto dngs = m_current_path.getChildFiles("*.dng");
    m_current_files.clear();
    m_current_files.resize((dngs.size() + m_img_per_row - 1) / m_img_per_row);
    for (size_t i = 0; i < dngs.size(); ++i)
    {
        PrevImg img;
        img.path = dngs[i];
        m_current_files[i / m_img_per_row].prev_imgs.push_back(img);
    }
}

void FileBrowser::updatePreviewImages(float scroll_pos_y, float region_width, float region_height, int img_per_row)
{
    float size_x = (region_width - m_img_per_row * m_prev_spacing_x) / m_img_per_row;
    float y = 0.0f;
    
    for (auto & fp : m_current_files)
    {
        float x = 0;
        float max_size_y = fp.row_height;

        for (auto & img : fp.prev_imgs)
        {
            size_x = float((int(size_x) / 4) * 4);
            if (img.size_x != size_x)
            {

                //auto t = std::chrono::steady_clock::now();
                img.size_x = size_x;
                if (!img.loader)
                {
                    img.loader.reset(new rl::RawFileLoader());
                    img.loader->parse(img.path.getPath());
                }
                int w, h;
                img.loader->getPreviewSize(w, h, int(img.size_x));

                //std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - t;
                //std::cout << elapsed.count() << std::endl;
                img.size_y = img.size_x * h / (float)w;

                img.size_x = float((int(img.size_x) / 4) * 4);
                img.size_y = float((int(img.size_y) / 4) * 4);
                if (max_size_y < img.size_y)
                    max_size_y = img.size_y;
                img.pos_x = x;
                img.pos_y = y;
            }

            bool visible = y + img.size_y + 30 >= scroll_pos_y && y <= scroll_pos_y + region_height + 30;

            if (!img.visible && visible)
            {
                cv::Mat prev_image, prev_img;

                //if (prev_img.empty())
                {
                    img.loader->readPreview(prev_image, int(img.size_x));

                    cv::resize(prev_image, prev_img,
                        cv::Size((int(img.size_x) / 4) * 4, (int(img.size_y) / 4) * 4));
                }

                img.visible = true;
                GLuint tex_id;
                glGenTextures(1, &tex_id);
                img.tex_id = int(tex_id);
                glBindTexture(GL_TEXTURE_2D, tex_id);
                //regular sampler params
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                //need to set GL_NEAREST
                //(not GL_NEAREST_MIPMAP_* which would cause CL_INVALID_GL_OBJECT later)
                glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, prev_img.cols, prev_img.rows,
                    0, GL_RGB, GL_UNSIGNED_BYTE, prev_img.data);
            }
            else if (img.visible && !visible)
            {
                img.visible = false;
                GLuint tex_id = GLuint(img.tex_id);
                glDeleteTextures(1, &tex_id);
            }

            x += size_x + 2 * m_prev_spacing_x;

        }
        if (max_size_y != fp.row_height)
            fp.row_height = max_size_y + 2 * m_prev_spacing_y;
        y += fp.row_height;
        
    }
}

FileBrowser::PrevImg::~PrevImg()
{
    if (tex_id >= 0)
    {
        GLuint texid = GLuint(tex_id);
        glDeleteTextures(1, &texid);
    }
}

}
}

