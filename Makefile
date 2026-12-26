# Standalone project. HOST tests require a POSIX machine with g++ and OpenSSL development headers.
QCC ?= qcc
.NOTPARALLEL:
.DEFAULT_GOAL := all
build/ui-preview/NpmManager/libNpmManager.so build/lab/NpmManager/libNpmManager.so: hmi/agent_start.hpp hmi/manager_texts.inc
CXXFLAGS = -O2 -Wall -D_QNX_SOURCE -march=armv7-a -mfpu=vfpv3 -mfloat-abi=softfp
.PHONY: all resources test lab ui-preview
all: build/nbtpm-inspect
build:
	mkdir -p build
build/nbtpm-inspect: src/inspect.cpp src/fs.hpp src/settings.hpp | build
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -o $@ src/inspect.cpp -lcrypto -lang-c++
lab: resources build/lab/nbtpm build/lab/NpmManager/libNpmManager.so build/lab/nbtpm-boot-guard build/lab/nbtpm-recovery-probe
resources:
	python3 tools/resources.py
build/lab/nbtpm: src/main.cpp src/vehicle_speed.hpp src/dsi_client.inc src/manual_discovery.cpp src/manual_protocol.hpp src/engine.hpp src/package.hpp src/fs.hpp src/settings.hpp src/writable.hpp src/volume.hpp src/operation_lock.hpp src/ui_catalog.hpp
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_PLUGIN_CONTROL -Dmain=discoveryMain -c -o build/lab/plugin_control.o src/manual_discovery.cpp -lang-c++
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_LAB -DNBTPM_PLUGIN_CONTROL -o $@ src/main.cpp build/lab/plugin_control.o -lcrypto -lsocket -lang-c++
build/lab/nbtpm-boot-guard: src/boot_guard.cpp src/fs.hpp src/settings.hpp src/writable.hpp src/volume.hpp src/operation_lock.hpp hmi/approved_profiles.hpp tools/check_guard_binary.py Makefile
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_LAB -static -o $@ src/boot_guard.cpp -lcrypto -lang-c++
	python tools/check_guard_binary.py $@
build/lab/NpmManager/libNpmManager.so: hmi/manager.cpp hmi/reader_spawn.hpp hmi/framework.hpp hmi/start_guard.hpp hmi/approved_profiles.hpp src/engine.hpp src/fs.hpp src/settings.hpp src/ui_catalog.hpp
	$(QCC) -Vgcc_ntoarmv7le_gpp $(CXXFLAGS) -DNBTPM_LAB -fPIC -shared -Wl,-soname,libNpmManager.so -Wl,--allow-shlib-undefined -o $@ hmi/manager.cpp -lcrypto -lang-c++
build/lab:
	mkdir -p build/lab
ui-preview: build/ui-preview/nbtpm build/ui-preview/NpmManager/libNpmManager.so
	python tools/resources.py --output build/ui-preview/NpmManager
build/ui-preview/nbtpm: src/main.cpp src/vehicle_speed.hpp src/dsi_client.inc src/manual_discovery.cpp src/manual_protocol.hpp src/ui_catalog.hpp src/engine.hpp src/package.hpp src/fs.hpp src/settings.hpp src/writable.hpp src/volume.hpp src/operation_lock.hpp Makefile
	python -c "from pathlib import Path;Path('build/ui-preview/NpmManager').mkdir(parents=True,exist_ok=True)"
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_PLUGIN_CONTROL -Dmain=discoveryMain -c -o build/ui-preview/plugin_control.o src/manual_discovery.cpp -lang-c++
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_LAB -DNBTPM_PLUGIN_CONTROL -o $@ src/main.cpp build/ui-preview/plugin_control.o -lcrypto -lsocket -lang-c++
build/ui-preview/NpmManager/libNpmManager.so: hmi/manager.cpp hmi/reader_spawn.hpp hmi/framework.hpp hmi/start_guard.hpp hmi/approved_profiles.hpp src/engine.hpp src/fs.hpp src/settings.hpp src/ui_catalog.hpp Makefile
	python -c "from pathlib import Path;Path('build/ui-preview/NpmManager').mkdir(parents=True,exist_ok=True)"
	$(QCC) -Vgcc_ntoarmv7le_gpp $(CXXFLAGS) -DNBTPM_LAB -fPIC -shared -Wl,-soname,libNpmManager.so -Wl,--allow-shlib-undefined -o $@ hmi/manager.cpp -lcrypto -lang-c++
build/lab/nbtpm-recovery-probe: src/recovery_probe.cpp src/fs.hpp src/settings.hpp src/volume.hpp tools/check_guard_binary.py Makefile | build/lab
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -static -o $@ src/recovery_probe.cpp -lang-c++
	python tools/check_guard_binary.py $@
build/lab/nbtpm-manual-discovery: src/manual_discovery.cpp src/manual_protocol.hpp src/fs.hpp Makefile | build/lab
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -o $@ src/manual_discovery.cpp -lcrypto -lang-c++
build/lab/nbtpm-manual-registration: src/manual_discovery.cpp src/manual_protocol.hpp src/fs.hpp Makefile | build/lab
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_REGISTRATION_CHECK -o $@ src/manual_discovery.cpp -lcrypto -lang-c++
build/lab/nbtpm-manual-version: src/manual_discovery.cpp src/manual_protocol.hpp src/fs.hpp Makefile | build/lab
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_VERSION_CHECK -o $@ src/manual_discovery.cpp -lcrypto -lang-c++
build/lab/nbtpm-manual-load: src/manual_discovery.cpp src/manual_protocol.hpp src/fs.hpp src/settings.hpp src/operation_lock.hpp src/engine.hpp src/package.hpp hmi/start_guard.hpp hmi/approved_profiles.hpp Makefile | build/lab
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_LOAD_CHECK -o $@ src/manual_discovery.cpp -lcrypto -lang-c++
build/lab/nbtpm-registered-start: src/manual_discovery.cpp src/manual_protocol.hpp src/registered_start.hpp src/fs.hpp src/settings.hpp src/operation_lock.hpp src/engine.hpp src/package.hpp hmi/start_guard.hpp hmi/approved_profiles.hpp Makefile | build/lab
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_REGISTERED_CHECK -o $@ src/manual_discovery.cpp -lcrypto -lang-c++
build/lab/nbtpm-store-install: src/manual_discovery.cpp src/store_install.hpp src/store_session_start.hpp src/store_unload_history.hpp src/ram_payload.hpp src/store_baseline.hpp src/store_install_pins.hpp src/qnx_process.hpp src/process_modules.hpp src/manual_protocol.hpp src/fs.hpp src/settings.hpp src/operation_lock.hpp hmi/start_guard.hpp hmi/approved_profiles.hpp Makefile | build/lab
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_STORE_INSTALL -o $@ src/manual_discovery.cpp -lcrypto -lang-c++
build/lab/nbtpm-store-unload: src/manual_discovery.cpp src/store_unload.hpp src/store_baseline.hpp src/store_install_pins.hpp src/qnx_process.hpp src/process_modules.hpp src/manual_protocol.hpp src/fs.hpp src/settings.hpp src/operation_lock.hpp hmi/approved_profiles.hpp Makefile | build/lab
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_STORE_UNLOAD -o $@ src/manual_discovery.cpp -lcrypto -lang-c++
build/ui-preview/NpmManager/libNpmManager.so build/lab/NpmManager/libNpmManager.so build/ui-preview/nbtpm build/lab/nbtpm-store-install: src/store_autostart.hpp src/store_manifest.hpp
build/lab/nbtpm-store-lifecycle: src/store_lifecycle.cpp src/store_lifecycle.hpp src/store_autostart.hpp src/store_manifest.hpp src/store_baseline.hpp src/store_install_pins.hpp src/qnx_process.hpp src/process_modules.hpp src/engine.hpp src/fs.hpp src/settings.hpp src/volume.hpp src/operation_lock.hpp hmi/approved_profiles.hpp Makefile | build/lab
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -o $@ src/store_lifecycle.cpp -lcrypto -lang-c++
test:
	python3 tests/test_manager.py
	python3 tests/test_boot_guard.py
	python3 tests/test_inspect_readonly.py
	python3 tests/test_settings.py
	python3 tests/test_volume_mode.py
	python3 tests/test_guard_binary.py
	python3 tests/test_recovery_probe.py
	python3 tests/test_startup_review.py
	python3 tests/test_manual_protocol.py
	python3 tests/test_gap_service_state.py
	python3 tests/test_catalog_archive.py
	python3 tests/test_install_result.py
	python3 tests/test_companion_inbox.py
	python3 tests/test_companion_zip.py
	python3 tests/test_companion_session.py
	python3 tests/test_companion_process_table.py
	python3 tests/test_companion_install_result.py
	python3 tests/test_manual_registration.py
	python3 tests/test_manual_version.py
	python3 tests/test_manual_load.py
	python3 tests/test_operation_lock.py
	python3 tests/test_registered_start.py
	python3 tests/test_ui_catalog.py
	python3 tests/test_ui_resources.py
	python3 tests/test_ui_hmi.py
	python3 tests/test_reader_spawn.py
	python3 tests/test_process_modules.py
	python3 tests/test_ram_payload.py
	python3 tests/test_store_install.py
	python3 tests/test_store_session_start.py
	python3 tests/test_store_unload.py
	python3 tests/test_store_unload_transport.py
