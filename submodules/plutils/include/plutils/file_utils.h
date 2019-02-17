#pragma once
#include <string>
#include <vector>
namespace plu
{

std::string getHome();
std::vector<std::string> getRootFolders();

// Path delimiter symbol for the current OS.
const std::string& pathDelim();

// Path to appdata folder.
const std::string& appdataPath();

struct FilePath
{
    FilePath(const std::string & fname = "");
    void setPath(const std::string & fname);
    std::string getPath() const;
    std::string getName() const;
    std::string getNameOnly() const;
    std::string getDirPath() const;
    std::string getParentDir() const;
    std::string getRootDir() const;
    bool isDirectory() const;
    std::vector<FilePath> getChilds(const std::string & pattern) const;
    std::vector<FilePath> getChildDirs(const std::string & pattern) const;
    std::vector<FilePath> getChildFiles(const std::string & pattern) const;

private:
    std::string m_path_str;

};




}