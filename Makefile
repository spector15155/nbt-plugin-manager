# Standalone project. HOST tests require a POSIX machine with g++ and OpenSSL development headers.
QCC ?= qcc
.NOTPARALLEL:
CXXFLAGS = -O2 -Wall -D_QNX_SOURCE -march=armv7-a -mfpu=vfpv3 -mfloat-abi=softfp
.PHONY: all resources test lab
all: build/nbtpm-inspect
build:
	mkdir -p build
build/nbtpm-inspect: src/inspect.cpp src/fs.hpp src/settings.hpp | build
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -o $@ src/inspect.cpp -lcrypto -lang-c++
lab: resources build/lab/nbtpm build/lab/NpmManager/libNpmManager.so build/lab/nbtpm-boot-guard
resources:
	python3 tools/resources.py
build/lab/nbtpm: src/main.cpp src/engine.hpp src/package.hpp src/fs.hpp src/settings.hpp src/writable.hpp
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_LAB -o $@ src/main.cpp -lcrypto -lsocket -lang-c++
build/lab/nbtpm-boot-guard: src/boot_guard.cpp src/fs.hpp src/settings.hpp src/writable.hpp hmi/approved_profiles.hpp
	$(QCC) -Vgcc_ntoarmv7le_cpp $(CXXFLAGS) -DNBTPM_LAB -o $@ src/boot_guard.cpp -lcrypto -lang-c++
build/lab/NpmManager/libNpmManager.so: hmi/manager.cpp hmi/framework.hpp hmi/start_guard.hpp hmi/approved_profiles.hpp src/engine.hpp src/fs.hpp src/settings.hpp
	$(QCC) -Vgcc_ntoarmv7le_gpp $(CXXFLAGS) -DNBTPM_LAB -fPIC -shared -Wl,-soname,libNpmManager.so -Wl,--allow-shlib-undefined -o $@ hmi/manager.cpp -lcrypto -lang-c++
test:
	python3 tests/test_manager.py
	python3 tests/test_boot_guard.py
	python3 tests/test_inspect_readonly.py
	python3 tests/test_settings.py
