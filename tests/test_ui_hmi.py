"""Run the production renderer against fake BMW APIs; no vendor library or HU execution."""
from pathlib import Path
import subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#define NBTPM_LAB
#define NBTPM_HOST
#include <unistd.h>
inline void uiFixtureSync(){}
#define sync uiFixtureSync
#include <sys/wait.h>
#include <errno.h>
int waitMode=0;
pid_t readerWait(pid_t pid,int* status,int){if(waitMode==1){errno=ECHILD;return -1;}if(waitMode==2){*status=0;return pid;}return 0;}
#define waitpid readerWait
#include "hmi/manager.cpp"
#include <map>
#include <assert.h>
namespace fixture {
std::map<unsigned,std::string> strings;std::map<unsigned,bool> booleans;
std::map<unsigned,unsigned> images,textIds;std::map<unsigned long,bool> properties;unsigned posts=0,event=0;
}
namespace bmw {
template<typename T> BasicString<T>::BasicString(const T* p):data(0){size_t n=0;while(p[n])++n;data=new T[n+1];for(size_t i=0;i<=n;++i)data[i]=p[i];}
template<typename T> BasicString<T>::BasicString(const BasicString<T>& p):data(0){size_t n=0;while(p.data[n])++n;data=new T[n+1];for(size_t i=0;i<=n;++i)data[i]=p.data[i];}
template<typename T> BasicString<T>::~BasicString(){delete[]data;}
template class BasicString<char>;
Parcel::Parcel(bool on){memset(storage,0,sizeof(storage));storage[0]=on?1:0;}
Parcel::~Parcel(){}void Parcel::readBool(bool& value)const{value=storage[0]!=0;}
ImageID::ImageID(unsigned n):id(n),type(0x2b){}
TextID::TextID(unsigned n):id(n),type(0x28){}
PluginApp::PluginApp(IDispatcher&,BasicString<char>,unsigned,unsigned,RHMIInterfaceVersion,const Bundle&,const Bundle&){}
void PluginApp::addHandler(unsigned,const ActionDelegate&){}
void PluginApp::addHandler(unsigned,unsigned,const ActionDelegate&){}
void PluginApp::post(Runnable*,unsigned){++fixture::posts;}
void PluginApp::triggerEvent(unsigned id){fixture::event=id;}
void PluginApp::updateModel(unsigned id,const char* value){fixture::strings[id]=value;}
void PluginApp::updateModel(unsigned id,bool value){fixture::booleans[id]=value;}
void PluginApp::updateModel(unsigned id,const ImageID& value){unsigned raw=0;memcpy(&raw,&value,sizeof(raw));fixture::images[id]=raw;}
void PluginApp::updateModel(unsigned id,const TextID& value){unsigned raw=0;memcpy(&raw,&value,sizeof(raw));fixture::textIds[id]=raw;}
void PluginApp::setProperty(unsigned component,unsigned id,const Parcel& value){bool raw=false;value.readBool(raw);fixture::properties[component*100UL+id]=raw;}
bool PluginApp::onInit(){return true;}void PluginApp::onFinalize(){}
}
int main(int argc,char** argv){
    assert(argc==2);settings=npm::SettingsRoot(argv[1]);
    unsigned char storage[sizeof(bmw::PluginApp)]={0};app=reinterpret_cast<bmw::PluginApp*>(storage);
    npm::uicatalog::Catalog data;npm::uicatalog::Row row;row.id="NbtAad";row.enabled=1;row.autostart=1;data.rows.push_back(row);
    row.id="NpmDemo";row.kind=3;row.autostart=0;data.rows.push_back(row);
    row.id="NpmUnknown";row.kind=0;row.version="1.2.3";row.enabled=2;row.autostart=2;data.rows.push_back(row);render(data);
    assert(fixture::strings[200]=="Android Auto" && fixture::strings[201]=="NpmDemo");
    assert(fixture::images[240]==55002 && fixture::images[241]==55003);
    for(unsigned i=0;i<8;++i){rowSlots[i]=i;assert(fixture::properties[(280+i)*100UL+3]==(i<3));}
    bmw::Parcel requested(true);assert(openRow(&rowSlots[0],requested));assert(fixture::event==50);
    assert(fixture::textIds[5]==text::LoadNow && fixture::properties[7601] && fixture::booleans[44]);assert(fixture::properties[7201] && fixture::properties[7301]);
    data.rows[0].autostart=0;std::swap(data.rows[0],data.rows[1]);render(data);
    assert(selected==1 && !fixture::booleans[44]);
    std::swap(data.rows[0],data.rows[1]);render(data);
    assert(openRow(&rowSlots[2],requested));assert(!fixture::properties[7203] && !fixture::properties[7603] && !fixture::properties[7303]);
    assert(fixture::properties[7701] && fixture::properties[7703]);
    assert(adopt(0,requested));assert(catalog.rows[2].kind==4);assert(fixture::textIds[42]==text::Adopted);
    assert(fixture::textIds[47]==text::Version && fixture::strings[41]=="1.2.3");assert(!fixture::properties[7701]);
    assert(npm::read(settings.file("adopted-NpmUnknown"),128).find("NBTPM-ADOPT-1")==0);assert(!adopt(0,requested));
    data.rows[2].kind=npm::uicatalog::NativePackage;
    render(data);assert(fixture::textIds[42]==text::Managed);
    assert(!fixture::properties[7703] && !fixture::properties[7701]);
    const char* hidden[]={"NpmManager","NpmManagerPreview","ActiveSeating","SecurityMenu"};
    for(unsigned i=0;i<4;++i){npm::uicatalog::Catalog denied;row.id=hidden[i];denied.rows.push_back(row);bool blocked=false;try{render(denied);}catch(const npm::Error&){blocked=true;}assert(blocked);}
    data.rows.clear();for(unsigned i=0;i<32;++i){row.id="NpmDemo";data.rows.push_back(row);}render(data);
    assert(fixture::properties[31103]);
    data.rows.resize(33);bool rejected=false;try{render(data);}catch(const npm::Error&){rejected=true;}assert(rejected);
    data.rows.clear();render(data);for(unsigned i=0;i<8;++i)assert(!fixture::properties[(280+i)*100UL+3]);
    npm::uicatalog::Catalog snapshot;row.id="NbtAad";row.kind=0;snapshot.rows.push_back(row);
    request=std::string(32,'b');polling=true;failed=false;readerPending=true;readerDeadline=monotonic()+20000000000ULL;
    npm::atomicText(settings.file("ui-catalog"),npm::uicatalog::encode(snapshot,(unsigned)getpid(),request));
    child=123;waitMode=1;unsigned posted=fixture::posts;poll(0);
    assert(child==0 && !readerPending && !polling && catalog.rows.size()==1 && fixture::posts==posted);
    poll(0);assert(fixture::posts==posted); // no permanent idle timer or repeated render
    npm::atomicText(settings.file("ui-catalog"),npm::uicatalog::encode(snapshot,(unsigned)getpid(),std::string(32,'c')));
    polling=true;readerPending=true;readerDeadline=monotonic()+20000000000ULL;child=123;poll(0);assert(readerPending && !failed);
    readerDeadline=1;poll(0);assert(!readerPending && failed && !polling && fixture::textIds[11]==text::ListTimeout);
    // A late PluginLoad result belongs to the original row, even after navigation.
    failed=false;data.rows.clear();row.id="NpmFirst";row.kind=3;row.enabled=1;row.autostart=0;data.rows.push_back(row);
    row.id="NpmSecond";data.rows.push_back(row);render(data);
    controlIndex=0;controlEnable=true;controlPending=true;controlChild=456;controlDeadline=monotonic()+25000000000ULL;polling=true;
    assert(openRow(&rowSlots[1],requested));assert(!fixture::properties[7201] && !fixture::properties[7301]);
    assert(!toggleAutostart(0,requested));assert(!adopt(0,requested));
    npm::atomicText(settings.file("plugin-control"),"NBTPM-CONTROL-1\nstatus=complete\n");waitMode=2;poll(0);
    assert(catalog.rows[0].enabled==1 && catalog.rows[1].enabled==1 && selected==1);
    assert(fixture::textIds[5]==text::LoadNow && fixture::properties[7201] && fixture::properties[7301]);
    // Results for autostart update the requested row after navigation.
    controlAutostart=true;controlIndex=0;controlEnable=true;controlPending=true;controlChild=456;polling=true;
    npm::atomicText(settings.file("plugin-control"),"mount diagnostic\nNBTPM-PLUGIN-AUTOSTART-1 0/NpmFirst/on\n");poll(0);
    assert(catalog.rows[0].autostart==1 && catalog.rows[1].autostart==0 && !fixture::booleans[44]);
    controlAutostart=false;
    // Failures and timeouts must be visible on the current plugin detail page.
    controlIndex=1;controlPending=true;controlChild=456;polling=true;
    npm::atomicText(settings.file("plugin-control"),"NBTPM-CONTROL-1\nstatus=refused\n");poll(0);
    assert(fixture::textIds[45]==text::RequestFailed && !fixture::properties[7503]);
    controlPending=true;controlChild=456;controlDeadline=1;polling=true;waitMode=0;settingsAvailability();poll(0);
    assert(!controlPending && fixture::textIds[45]==text::RequestTimeout);
    assert(!fixture::properties[7201]); // child still running: no second request
    waitMode=2;poll(0);assert(fixture::properties[7201]);
    detailMessage(autostartError("PM028: Plugin manifest is missing"),"PM028");
    assert(fixture::textIds[45]==text::ManifestMissing && fixture::strings[46]=="PM028");
    return 0;
}
'''
class HmiUiTests(unittest.TestCase):
 def test_inventory_rendering_unlocks_known_settings_and_hides_unused_rows(self):
    with tempfile.TemporaryDirectory() as temp:
        source=Path(temp)/'renderer.cpp';source.write_text(DRIVER);binary=Path(temp)/'renderer'
        root=Path(temp)/'fixture';(root/'var/opt/nbtpm').mkdir(parents=True,mode=0o700)
        subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT),str(source),'-lcrypto','-ldl','-o',str(binary)],check=True)
        subprocess.run([str(binary),str(root)],check=True,timeout=10)
if __name__=='__main__':unittest.main()
