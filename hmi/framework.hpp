// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
// Minimal reverse-engineered ABI declarations from milestone-7/rhmiapp. Not a BMW public SDK.
#include <stddef.h>
#ifndef NBTPM_FRAMEWORK_HPP
#define NBTPM_FRAMEWORK_HPP
namespace bmw {
class IDispatcher; class Bundle; class Runnable;
class Parcel {
public:
    explicit Parcel(bool);~Parcel();void readBool(bool&) const;
private: unsigned char storage[32];
};
class ImageID {
public: explicit ImageID(unsigned);
private: unsigned id,type;
};
class TextID {
public: explicit TextID(unsigned);
private: unsigned id,type;
};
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
    void addHandler(unsigned, unsigned, const ActionDelegate&);
    void post(Runnable*, unsigned);
    void triggerEvent(unsigned);
    void updateModel(unsigned, const char*);
    void updateModel(unsigned, bool);
    void updateModel(unsigned, const ImageID&);
    void updateModel(unsigned, const TextID&);
    void setProperty(unsigned, unsigned, const Parcel&);
    bool onInit(); void onFinalize();
private: unsigned char storage[0x200];
};
}
#endif
