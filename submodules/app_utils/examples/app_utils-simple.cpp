#include <iostream>
#include <string>
#include <app_utils/app_utils.h>
using namespace std;

int main(int argc, const char * argv[])
{
    au::AppCfgData data;
    data.selected_platform = "tmp_platform";
    
    for (int i = 0; i < 2; ++i)
    {
        au::DeviceConfig cfg1;
        cfg1.devices.push_back("dev" + to_string(i));
        cfg1.devices.push_back("dev" + to_string(i));
        cfg1.platform_name = "tmp_platform" + to_string(i);
        cfg1.selected_device = "dev1";
        data.device_config.push_back(cfg1);
    }
    data.user_directories.batch_conversion_open_directory = "dir1";
    data.user_directories.batch_conversion_save_directory = "dir2";
    data.user_directories.opened_files.push_back("file1");
    data.user_directories.opened_files.push_back("file2");
    data.user_directories.opened_files.push_back("file3");
    data.user_directories.open_directory = "dir3";
    data.user_directories.save_directory = "dir4";
    au::ApplicationConfig cfg;
    cfg.setCfg(data);
    return 0;
}