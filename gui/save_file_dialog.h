#pragma once
#include <string>
#include <plutils/file_utils.h>

namespace pl
{

class SaveFileDialog
{
public:
    SaveFileDialog();
    void show(const std::string & title, const std::string & formats);
    void setCurrentDirectory(const std::string & direcotry);
    bool update();
    std::string getCurrentDirectory() const;
    std::string getFileNameSaveTo() const;
    ~SaveFileDialog();
private:
    void updateCurrentLists();
private:
    std::string m_title;
    std::string m_formats;
    plu::FilePath m_current_path;
    std::string m_selected_file_name;
    std::vector<plu::FilePath> m_current_dirs;
    std::vector<plu::FilePath> m_current_files;
    std::string m_file_name_to_save;
};

}