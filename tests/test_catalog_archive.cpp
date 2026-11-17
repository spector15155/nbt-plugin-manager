// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#include "../companion/catalog_archive.hpp"
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 6) return 2;
    try {
        npmcompanion::CatalogArchiveResult r = npmcompanion::validateCatalogArchive(
            argv[1], argv[2], argv[3], strtoul(argv[4], NULL, 10), argv[5]);
        std::cout << "release=" << r.releaseId << " package=" << r.packageId << " version=" << r.version
                  << " firmware_deferred=" << (r.firmwareDeferred ? 1 : 0)
                  << " needs_firmware_binding=" << (r.requiresFirmwareBinding ? 1 : 0)
                  << " needs_manifest_normalization=" << (r.requiresManifestNormalization ? 1 : 0) << "\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n"; return 1;
    }
}
