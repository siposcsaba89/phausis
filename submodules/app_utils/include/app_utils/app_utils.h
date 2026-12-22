#pragma once
#include <vector>
#include <inttypes.h>
#include <string>

namespace au
{
/// directory of the running program, without a trailing separator
std::string executableDirectory();

struct DeviceConfig
{
    std::string platform_name = "default";
    std::vector<std::string> devices;
    std::string selected_device = "default";
};

struct UserDirectories
{
    std::string open_directory = "./";
    std::string save_directory = "./";
    std::string batch_conversion_open_directory = "./";
    std::string batch_conversion_save_directory = "./";
    std::vector<std::string> opened_files;
};

struct AppCfgData
{
    std::vector<DeviceConfig> device_config; /// storing opencl/cuda configuration of the application
    std::string selected_platform = "default";
    UserDirectories user_directories; /// storing latest used directories
};

class ApplicationConfig
{
public:
    ApplicationConfig();
    ~ApplicationConfig();
    const AppCfgData & getCfg() const;
    AppCfgData & getCfg();
    void setCfg(const AppCfgData & data);
private:
    void writeCfgToFile(const std::string & fname);
    void readCfgFromFile(const std::string & fname);
private:
    AppCfgData m_cfg_data;

};
}