#include <boost/filesystem.hpp>
#include "../include/app_utils/app_utils.h"
#include <plutils/file_utils.h>
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/foreach.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/filesystem/operations.hpp>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace au
{
std::string executableDirectory()
{
#ifdef _WIN32
    std::vector<wchar_t> path(32768);
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    if (length == 0 || length == path.size())
        throw std::runtime_error("Cannot get the path of the executable");
    return boost::filesystem::path(path.data()).parent_path().string();
#else
    return boost::filesystem::read_symlink("/proc/self/exe").parent_path().string();
#endif
}

namespace pt = boost::property_tree;

ApplicationConfig::ApplicationConfig()
{
    const std::string app_cfg_path = plu::appdataPath();
    readCfgFromFile(app_cfg_path + "/application_config.json");
}

ApplicationConfig::~ApplicationConfig()
{
    const std::string app_cfg_path = plu::appdataPath();
    if (!boost::filesystem::exists(app_cfg_path))
        boost::filesystem::create_directories(app_cfg_path);
    writeCfgToFile(app_cfg_path + "/application_config.json");
}

const AppCfgData & ApplicationConfig::getCfg() const
{
    return m_cfg_data;
}

AppCfgData & ApplicationConfig::getCfg()
{
    return m_cfg_data;
}

void au::ApplicationConfig::setCfg(const AppCfgData & data)
{
    m_cfg_data = data;
}
void ApplicationConfig::writeCfgToFile(const std::string & fname)
{
    // Create empty property tree object
    pt::ptree tree;
    // Use the throwing version of get to find the debug filename.
    // If the path cannot be resolved, an exception is thrown.

    tree.put("device.selected_platform", m_cfg_data.selected_platform);

    BOOST_FOREACH(const DeviceConfig &dcfg, m_cfg_data.device_config)
    {
        std::string key = "device.platforms." + dcfg.platform_name;
        tree.put(key + ".selected_device", dcfg.selected_device);

        BOOST_FOREACH(const std::string & s, dcfg.devices)
        {
            tree.add(key + ".devices.device", s);
        }
    }

    tree.put("user_dirs.open_directory", m_cfg_data.user_directories.open_directory);

    tree.put("user_dirs.save_directory", m_cfg_data.user_directories.save_directory);
    tree.put("user_dirs.batch_conversion_open_directory", m_cfg_data.user_directories.batch_conversion_open_directory);

    tree.put("user_dirs.batch_conversion_save_directory", m_cfg_data.user_directories.batch_conversion_save_directory);

    BOOST_FOREACH(const std::string &s, m_cfg_data.user_directories.opened_files)
    {
        // The data function is used to access the data stored in a node.
        tree.add("user_dirs.opened_files.file", s);

    }
    // Parse the XML into the property tree.
    pt::write_json(fname, tree);

}
void ApplicationConfig::readCfgFromFile(const std::string & fname)
{
    // Create empty property tree object
    pt::ptree tree;

    try
    {
        // Parse the XML into the property tree.
        pt::read_json(fname, tree);
    }
    catch (boost::exception&)
    {
        return;
    }

    // Use the throwing version of get to find the debug filename.
    // If the path cannot be resolved, an exception is thrown.

    auto selected_platform = tree.get_optional<std::string>("device.selected_platform");
    if (selected_platform)
        m_cfg_data.selected_platform = selected_platform.get();
    auto opt_child = tree.get_child_optional("device.platforms");
    if (opt_child)
    {
        BOOST_FOREACH(pt::ptree::value_type &v, opt_child.get())
        {

            DeviceConfig dev_cfg;

            dev_cfg.platform_name = v.first;
            std::string key = "device.platforms." + dev_cfg.platform_name;
            auto opt = v.second.get_optional<std::string>("selected_device");
            if (opt)
                dev_cfg.selected_device = opt.get();

            BOOST_FOREACH(pt::ptree::value_type &v, v.second.get_child("devices"))
            {
                dev_cfg.devices.push_back(v.second.data());
            }
            m_cfg_data.device_config.emplace_back(dev_cfg);
            // The data function is used to access the data stored in a node.
            //m_modules.insert(v.second.data());
        }

    }
    auto open_directory = tree.get_optional<std::string>("user_dirs.open_directory");
    if (open_directory)
        m_cfg_data.user_directories.open_directory = open_directory.get();

    auto save_directory = tree.get_optional<std::string>("user_dirs.save_directory");
    if (save_directory)
        m_cfg_data.user_directories.save_directory = save_directory.get();

    auto batch_conversion_open_directory = tree.get_optional<std::string>("user_dirs.batch_conversion_open_directory");
    if (batch_conversion_open_directory)
        m_cfg_data.user_directories.batch_conversion_open_directory = batch_conversion_open_directory.get();

    auto batch_conversion_save_directory = tree.get_optional<std::string>("user_dirs.batch_conversion_save_directory");
    if (batch_conversion_save_directory)
        m_cfg_data.user_directories.batch_conversion_save_directory = batch_conversion_save_directory.get();
    opt_child = tree.get_child_optional("user_dirs.opened_files");
    if (opt_child)
    {
        BOOST_FOREACH(pt::ptree::value_type &v, opt_child.get())
        {
            // The data function is used to access the data stored in a node.
            m_cfg_data.user_directories.opened_files.push_back(v.second.data());
        }
    }
}
}