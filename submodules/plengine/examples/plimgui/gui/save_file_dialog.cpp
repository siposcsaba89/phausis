#include "save_file_dialog.h"
#include <imgui.h>
#include <algorithm>

namespace pl
{

SaveFileDialog::SaveFileDialog()
{
}

void SaveFileDialog::show(const std::string & title, const std::string & formats)
{
    m_formats = formats;
    m_title = title;
    updateCurrentLists();
    ImGui::OpenPopup(title.c_str());
}

void SaveFileDialog::setCurrentDirectory(const std::string & direcotry)
{
    m_current_path = direcotry;
}

bool SaveFileDialog::update()
{
    bool status = false;
    ImGui::SetNextWindowSize(ImVec2(800, 650));
    if (ImGui::BeginPopupModal(m_title.c_str()))
    {
        ImGui::Text(m_current_path.getPath().c_str());
        ImGui::BeginChild("Dirs", ImVec2(200,500), true,
                          ImGuiWindowFlags_HorizontalScrollbar);

        auto letters = plu::getRootFolders();

        if (letters.size() > 0)
        {
            static std::string current_item = m_current_path.getRootDir();
            std::string prev_item = current_item;
            if (ImGui::BeginCombo("##", current_item.c_str()))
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
                updateCurrentLists();
            }

        }
        for (auto & fp : m_current_dirs)
        {
            if (ImGui::Button(fp.getName().c_str()))
            {
                m_current_path = fp;
                updateCurrentLists();
                break;
            }
        }
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("Files", ImVec2(0, 500), true,
                          ImGuiWindowFlags_HorizontalScrollbar);
        static std::vector<char> text(1024, 0);

        if (m_current_files.size() > 0)
        {

            for (auto & fp : m_current_files)
            {
                if (ImGui::Button(fp.getName().c_str()))
                {
                    memset(text.data(), 0, text.size());
                    // bounded copy, always leave room for the NUL terminator
                    const std::string & fname = fp.getName();
                    const size_t n = std::min(fname.size(), text.size() - 1);
                    memcpy(text.data(), fname.c_str(), n);
                    text[n] = '\0';
                }
            }
        }
        else
        {
            ImGui::Text("There is no file in this folder...");
        }
        ImGui::EndChild();

        ImGui::Separator();
        ImGui::InputText("Filename", text.data(), text.size());
        ImGui::SameLine();
        if (ImGui::Button("Save"))
        {
            bool file_exists = false;
            std::string f_name = text.data();

            for (auto & f : m_current_files)
            {
                if (f.getName() == f_name)
                {
                    file_exists = true;
                    break;
                }
            }
            if (f_name == "")
            {
                ImGui::OpenPopup("Warning");
            }
            else
            {
                m_file_name_to_save = m_current_path.getPath() + "\\" + text.data();
                if (file_exists)
                {
                    ImGui::OpenPopup("Warning File exists");
                }
                else
                {
                    status = true;
                    ImGui::CloseCurrentPopup();
                    std::fill(text.begin(), text.end(), 0);
                }
            }
        }

        if (ImGui::BeginPopupModal("Warning"))
        {
            ImGui::Text("File name must not be empty");
            if (ImGui::Button("Ok"))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        if (ImGui::BeginPopupModal("Warning File exists"))
        {
            bool overwrite = false;
            ImGui::Text("Woud like to overvrite the existing file?");
            if (ImGui::Button("yes"))
            {
                status = true;
                overwrite = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("no"))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
            if (overwrite)
            {
                ImGui::CloseCurrentPopup();
                std::fill(text.begin(), text.end(), 0);
            }

        }

        ImGui::SameLine();
        if (ImGui::Button("close"))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup(); // matches the successful BeginPopupModal above
    }
    return status;
}

std::string SaveFileDialog::getCurrentDirectory() const
{
    return m_current_path.getDirPath();
}

std::string SaveFileDialog::getFileNameSaveTo() const
{
    return m_file_name_to_save;
}

SaveFileDialog::~SaveFileDialog()
{
}

void SaveFileDialog::updateCurrentLists()
{
    m_current_dirs = m_current_path.getChildDirs("*");
    m_current_files = m_current_path.getChildFiles(m_formats);
}

}
