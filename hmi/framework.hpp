// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
// Minimal reverse-engineered ABI declarations from milestone-7/rhmiapp. Not a BMW public SDK.
#include <stddef.h>
namespace bmw {
class IDispatcher; class Bundle; class Parcel; class Runnable;
enum RHMIInterfaceVersion { RHMI_INTERFACE_VERSION_1 = 1 };
template<typename T> class BasicString {
public: BasicString(const T*); BasicString(const BasicString&); ~BasicString(); const T* raw() const { return data; }
private: T* data;
};
template<typename R, typename A1, typename A2, typename A3, typename A4> struct Delegate {
    void* object; R (*stub)(void*, A1);
};
typedef Delegate<bool, const Parcel&, void, void, void> ActionDelegate;
class PluginApp {
public:
    PluginApp(IDispatcher&, BasicString<char>, unsigned, unsigned, RHMIInterfaceVersion, const Bundle&, const Bundle&);
    void addHandler(unsigned, const ActionDelegate&);
    void post(Runnable*, unsigned);
    void updateModel(unsigned, const char*);
    bool onInit(); void onFinalize();
private: unsigned char storage[0x200];
};
}
