// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#include "../companion/install_result.hpp"
#include <fstream>
#include <iostream>
#include <sstream>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        std::ifstream input(argv[1], std::ios::binary);
        if (!input) return 2;
        std::ostringstream raw; raw << input.rdbuf();
        npmcompanion::InstallResult result = npmcompanion::parseInstallResult(raw.str());
        std::cout << result.status << " " << result.stage << " fresh=" << result.freshInstall
                  << " files=" << result.filesInstalled << "\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n"; return 1;
    }
}
