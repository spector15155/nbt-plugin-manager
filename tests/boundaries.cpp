// Host-only tests of the actual callback and remount boundaries, with fake BMW methods.
#define NBTPM_LAB
#include "../hmi/manager.cpp"
#include "../src/writable.hpp"
#include <cassert>
static int initMode = 0, handlers = 0, posts = 0, models = 0, finalizes = 0;
static bool throwHandler = false, throwPost = false, throwModel = false, throwFinalize = false;
static void* fakeRunnable[5] = { 0, 0, 0, 0, 0 };
extern "C" void* dlsym(void*, const char*) throw() { return fakeRunnable; }
namespace bmw {
class IDispatcher {}; class Bundle {};
Parcel::Parcel(bool value){memset(storage,0,sizeof(storage));storage[0]=value?1:0;}
Parcel::~Parcel(){}void Parcel::readBool(bool& value)const{value=storage[0]!=0;}
ImageID::ImageID(unsigned value):id(value),type(0x2b){}
template<typename T> BasicString<T>::BasicString(const T*) : data(NULL) {}
template<typename T> BasicString<T>::BasicString(const BasicString&) : data(NULL) {}
template<typename T> BasicString<T>::~BasicString() {}
PluginApp::PluginApp(IDispatcher&, BasicString<char>, unsigned, unsigned, RHMIInterfaceVersion, const Bundle&, const Bundle&) {}
bool PluginApp::onInit() { if (initMode == 2) throw 42; return initMode != 0; }
void PluginApp::addHandler(unsigned, const ActionDelegate&) { ++handlers; if (throwHandler) throw 42; }
void PluginApp::addHandler(unsigned,unsigned,const ActionDelegate&) { ++handlers; if (throwHandler) throw 42; }
void PluginApp::post(Runnable*, unsigned) { ++posts; if (throwPost) throw 42; }
void PluginApp::triggerEvent(unsigned) { if(throwModel) throw 42; }
void PluginApp::updateModel(unsigned, const char*) { ++models; if (throwModel) throw 42; }
void PluginApp::updateModel(unsigned,bool) { ++models; if (throwModel) throw 42; }
void PluginApp::updateModel(unsigned,const ImageID&) { ++models; if (throwModel) throw 42; }
void PluginApp::setProperty(unsigned,unsigned,const Parcel&) {}
void PluginApp::onFinalize() { ++finalizes; if (throwFinalize) throw 42; }
}
static void badDestructor(void*) { throw 42; }
struct MountState { int rw, ro, operation; bool marker; std::string calls; };
static void fail(int mode, const char* text) { if (mode == 1) throw npm::Error("PM010", text); if (mode == 2) throw 42; }
struct FakeMount {
    MountState* s;
    int confirmation;
    void operator()(bool rw) const { s->calls += rw ? "W" : "R"; fail(rw ? s->rw : s->ro, rw ? "rw failed" : "ro failed"); }
    void confirmReadOnly() const { fail(confirmation, "confirmation failed"); s->marker = false; s->calls += "C"; }
};
struct FakeOperation {
    MountState* s;
    void operator()() const { s->calls += "O"; fail(s->operation, "operation failed"); }
};
int main() {
    for (int rw = 0; rw < 3; ++rw) for (int ro = 0; ro < 3; ++ro) for (int op = 0; op < 3; ++op) {
        MountState s = { rw, ro, op, true, "" }; FakeMount mount = { &s, 0 }; FakeOperation operation = { &s };
        bool caught = false; std::string error;
        try { npm::withWritable(mount, operation); } catch (const std::exception& e) { caught = true; error = e.what(); }
        assert(caught == (rw != 0 || ro != 0 || op != 0));
        assert(s.calls == std::string(rw ? "WR" : "WOR") + (ro ? "" : "C"));
        assert(s.marker == (ro != 0));
        if (ro) assert(error.find("READ-ONLY RESTORE FAILED") != std::string::npos);
        if (rw == 1) assert(error.find("rw failed") != std::string::npos);
        if (!rw && op == 1) assert(error.find("operation failed") != std::string::npos);
    }
    for (int rw = 0; rw < 3; ++rw) for (int op = 0; op < 3; ++op) for (int verify = 1; verify < 3; ++verify) {
        MountState s = { rw, 0, op, true, "" }; FakeMount mount = { &s, verify }; FakeOperation operation = { &s };
        bool caught = false;
        try { npm::withWritable(mount, operation); }
        catch (const std::exception& e) {
            caught = true; std::string error = e.what();
            assert(error.find("READ-ONLY RESTORE FAILED") != std::string::npos);
            if (rw == 1) assert(error.find("rw failed") != std::string::npos);
            if (!rw && op == 1) assert(error.find("operation failed") != std::string::npos);
        }
        assert(caught && s.marker && s.calls == (rw ? "WR" : "WOR"));
    }
    bmw::IDispatcher d; bmw::Bundle b; bmw::Parcel parcel(false);
    bmw::PluginApp self(d, bmw::BasicString<char>("test"), 1, 0, bmw::RHMI_INTERFACE_VERSION_1, b, b);
    app = &self;
    assert(!init(&self) && failed && !polling && handlers == 0 && posts == 0);
    failed = false; initMode = 2;
    assert(!init(&self) && failed && !polling && handlers == 0 && posts == 0);
    failed = false; initMode = 1; throwHandler = true;
    assert(!init(&self) && failed && !polling && handlers == 1 && posts == 0);
    failed = false; throwHandler = false; throwModel = true; handlers=0;
    assert(!init(&self) && failed && !polling && models == 1 && child==0);
    assert(!unavailable(NULL,parcel));
    failed = false; polling = true; child = 0; throwPost = true;throwModel=false;
    poll(NULL);assert(!failed && !polling && posts==0); // Completed inventory has no permanent idle timer.
    polling=true;readerPending=true;readerDeadline=monotonic()+20000000000ULL;
    poll(NULL); assert(failed && !polling && posts == 1);
    failed = false; polling = true; throwFinalize = true;
    finalize(&self); assert(failed && !polling && !app && finalizes == 1);
    failed = false; polling = true; app = &self;
    error(&self, 0, bmw::BasicString<char>("error")); assert(failed && !polling);
    failed = false; polling = true;
    void* vtable[2] = { NULL, (void*)&badDestructor }; void** object = vtable;
    destroy(&object); assert(failed && !polling);
    failed = false; app = NULL;
    assert(create(d, "test", b, b) == NULL); // No real matching firmware/arm in this host process.
    puts("27 mount combinations and HMI callback boundaries passed");
}
