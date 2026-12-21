#include <plutils/file_utils.h>
#include <cassert>
#include <iostream>
#ifdef WIN32 
#define HOME "USERPROFILE" 
#include "windows.h"
#else 
#define HOME "HOME" 
#endif 

#include <boost/filesystem.hpp>
#include <boost/regex.hpp>

std::string escapeRegex(const std::string &str) {
    boost::regex esc("([\\^\\.\\$\\[\\]\\*\\+\\?\\/\\\\])");
    std::string rep("\\\\\\1");
    return regex_replace(str, esc, rep, boost::match_default | boost::format_sed);
}

std::string wildcardToRegex(const std::string &pattern) {
    boost::regex esc("\\\\([\\*\\?])");
    std::string rep(".\\1");
    return regex_replace(escapeRegex(pattern), esc, rep, boost::match_default | boost::format_sed);
}


namespace plu
{

namespace fs = boost::filesystem;

std::string getHome()
{
    std::string homepath(getenv(HOME));

    if (fs::exists(homepath))
    {
        return homepath;
    }
    else
    {
       fs::path full_path(fs::current_path());
       return full_path.string();
    }
}

std::vector<std::string> getRootFolders()
{
    std::vector<std::string> ret;
#if WIN32
    // Initial Dummy drive
    CHAR myDrives[] = "A:\\";

    DWORD myDrivesBitMask = GetLogicalDrives();
    // Verifying the returned drive mask  
    if (myDrivesBitMask == 0)
    {
    }
        //wprintf(L"GetLogicalDrives() failed with error code: %d\n", GetLastError());
    else {
        //wprintf(L"This machine has the following logical drives:\n");
        while (myDrivesBitMask) {
            // Use the bitwise AND with 1 to identify 
            // whether there is a drive present or not. 
            if (myDrivesBitMask & 1) {
                // Printing out the available drives     
                //printf("drive %s -type = %d\n", myDrives, GetDriveType(myDrives));
                ret.push_back(myDrives);
            }
            // increment counter for the next available drive.   
            myDrives[0]++;
            // shift the bitmask binary right    
            myDrivesBitMask >>= 1;
        }
    }

#else
//#error "Missing implementation"
    ret.push_back("/");
#endif
    return ret;
}

const std::string & pathDelim()
{
    static const std::string delim =
        boost::filesystem::path("/").make_preferred().string();
    return delim;
}

const std::string & appdataPath()
{
#ifdef _WIN32
    static const std::string appdata = std::getenv("APPDATA")
        + pathDelim() + "PixelLight";
#else
    static const std::string appdata = std::getenv("HOME")
        + pathDelim() + ".boost_compute";
#endif
    return appdata;
}

FilePath::FilePath(const std::string & fname)
{
    m_path_str = fname;
}

void FilePath::setPath(const std::string & fname)
{
    m_path_str = fname;
}

std::string FilePath::getPath() const
{
    return m_path_str;
}

std::string FilePath::getName() const
{
    return fs::path(m_path_str).filename().string();
}

std::string FilePath::getNameOnly() const
{
    return fs::path(m_path_str).stem().string();
}

std::string FilePath::getDirPath() const
{
    if (fs::is_directory(m_path_str))
        return m_path_str;
    else
        return fs::path(m_path_str).parent_path().string();
}

std::string FilePath::getParentDir() const
{
    auto path = fs::path(m_path_str);
    //std::cout << path.root_path().string();
    
    if (path.has_parent_path() && path.has_root_path() && m_path_str != path.root_path())
        return path.parent_path().string();
    else
        return "";
}

std::string FilePath::getRootDir() const
{
    auto path = fs::path(m_path_str);
    if (path.has_root_path())
    {
        return path.root_path().string();
    }

    return std::string();
}

bool FilePath::isDirectory() const
{
    return fs::is_directory(m_path_str);
}

std::vector<FilePath> FilePath::getChilds(const std::string & pattern) const
{
    assert(fs::is_directory(m_path_str) && "file must be a directory");
    std::vector<FilePath> ret;
    boost::filesystem::path path(m_path_str);

    const boost::regex my_filter(wildcardToRegex(pattern));

    if (!path.empty())
    {
        namespace fs = boost::filesystem;

        fs::path apk_path(path);
        fs::directory_iterator end;

        for (fs::directory_iterator i(apk_path); i != end; ++i)
        {
            boost::smatch what;
            // Skip if not a file
            const fs::path cp = (*i);
            if ((boost::filesystem::is_regular_file(i->status()) &&
                boost::regex_match(cp.filename().string(), what, my_filter)) ||
                fs::is_directory(*i))
            {
                
                ret.push_back(cp.string());
            }
        }
    }
    return ret;
}

std::vector<FilePath> FilePath::getChildDirs(const std::string & pattern) const
{
    //assert(fs::is_directory(m_path_str) && "file must be a directory");
    if (!fs::is_directory(m_path_str))
    {
        return std::vector<FilePath>();
    }
    std::vector<FilePath> ret;
    boost::filesystem::path path(m_path_str);

    const boost::regex my_filter(wildcardToRegex(pattern));

    if (!path.empty())
    {
        namespace fs = boost::filesystem;

        fs::path apk_path(path);
        fs::directory_iterator end;

        for (fs::directory_iterator i(apk_path); i != end; ++i)
        {
            boost::smatch what;
            // Skip if not a file
            const fs::path cp = (*i);
            if (boost::regex_match(cp.filename().string(), what, my_filter) &&
                fs::is_directory(*i) && !fs::is_symlink(*i))
            {
                ret.push_back(cp.string());
            }
        }
    }
    return ret;
}

std::vector<FilePath> FilePath::getChildFiles(const std::string & pattern) const
{
    //assert(fs::is_directory(m_path_str) && "file must be a directory");
    if (!fs::is_directory(m_path_str))
    {
        return std::vector<FilePath>();
    }
    std::vector<FilePath> ret;
    boost::filesystem::path path(m_path_str);
    std::string tmp = wildcardToRegex(pattern);
    const boost::regex my_filter(wildcardToRegex(pattern));

    if (!path.empty())
    {
        namespace fs = boost::filesystem;

        fs::path apk_path(path);
        fs::directory_iterator end;

        for (fs::directory_iterator i(apk_path); i != end; ++i)
        {
            boost::smatch what;
            // Skip if not a file
            const fs::path cp = (*i);
            if ((boost::filesystem::is_regular_file(i->status()) &&
                boost::regex_match(cp.filename().string(), what, my_filter)))
            {

                ret.push_back(cp.string());
            }
        }
    }
    return ret;
}


}
