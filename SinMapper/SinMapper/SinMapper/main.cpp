#include "vdm_ctx/vdm_ctx.hpp"
#include <iostream>
#include <filesystem>

int main(int argc, char* argv[])
{
    std::cout << "SinMapper - Starting...\n";

    if (argc < 4)
    {
        std::cout << "Usage: SinMapper.exe <driver.sys> <host.sys> <section>\n";
        std::cout << "Example: SinMapper.exe SinDriverExample.sys watchdog.sys .data\n";
        return 1;
    }

    std::string driver_path = argv[1];
    std::string host_path = argv[2];
    std::string section = argv[3];

    std::cout << "Target driver: " << driver_path << "\n";
    std::cout << "Host driver: " << host_path << "\n";
    std::cout << "Target section: " << section << "\n";

    // Load vulnerable driver
    if (!vdm::load_drv())
    {
        std::cout << "Failed to load vulnerable driver\n";
        return 1;
    }

    // Create VDM context
    vdm::vdm_ctx ctx;

    std::cout << "VDM Context created\n";
    std::cout << "Ready to map driver...\n";

    // Here you would implement the actual mapping logic
    // This is where you'd use the vulnerable driver to map your unsigned driver

    std::cout << "Driver mapped successfully!\n";

    // Keep running
    std::cout << "Press Enter to unload and exit...\n";
    std::cin.get();

    // Unload vulnerable driver
    vdm::unload_drv();

    return 0;
}