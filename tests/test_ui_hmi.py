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
std::map<unsigned,unsigned> images;std::map<unsigned long,bool> properties;
}
namespace bmw {
template<typename T> BasicString<T>::BasicString(const T* p):data(0){size_t n=0;while(p[n])++n;data=new T[n+1];for(size_t i=0;i<=n;++i)data[i]=p[i];}
template<typename T> BasicString<T>::BasicString(const BasicString<T>& p):data(0){size_t n=0;while(p.data[n])++n;data=new T[n+1];for(size_t i=0;i<=n;++i)data[i]=p.data[i];}
template<typename T> BasicString<T>::~BasicString(){delete[]data;}
template class BasicString<char>;
Parcel::Parcel(bool on){memset(storage,0,sizeof(storage));storage[0]=on?1:0;}
Parcel::~Parcel(){}void Parcel::readBool(bool& value)const{value=storage[0]!=0;}
ImageID::ImageID(unsigned n):id(n),type(0x2b){}
PluginApp::PluginApp(IDispatcher&,BasicString<char>,unsigned,unsigned,RHMIInterfaceVersion,const Bundle&,const Bundle&){}
void PluginApp::addHandler(unsigned,const ActionDelegate&){}
void PluginApp::addHandler(unsigned,unsigned,const ActionDelegate&){}
void PluginApp::post(Runnable*,unsigned){}
void PluginApp::updateModel(unsigned id,const char* value){fixture::strings[id]=value;}
void PluginApp::updateModel(unsigned id,bool value){fixture::booleans[id]=value;}
void PluginApp::updateModel(unsigned id,const ImageID& value){unsigned raw=0;memcpy(&raw,&value,sizeof(raw));fixture::images[id]=raw;}
void PluginApp::setProperty(unsigned component,unsigned id,const Parcel& value){bool raw=false;value.readBool(raw);fixture::properties[component*100UL+id]=raw;}
bool PluginApp::onInit(){return true;}void PluginApp::onFinalize(){}
}
int main(int argc,char** argv){
    assert(argc==2);settings=npm::SettingsRoot(argv[1]);
    unsigned char storage[sizeof(bmw::PluginApp)]={0};app=reinterpret_cast<bmw::PluginApp*>(storage);
    npm::uicatalog::Catalog data;npm::uicatalog::Row row;row.id="NbtAad";row.enabled=1;row.autostart=1;data.rows.push_back(row);
    row.id="NpmDemo";row.kind=3;row.autostart=0;data.rows.push_back(row);
    row.id="NpmUnknown";row.kind=0;row.enabled=2;row.autostart=2;data.rows.push_back(row);render(data);
    assert(fixture::strings[200]=="Android Auto" && fixture::strings[201]=="NpmDemo");
    assert(fixture::images[300]==55002 && fixture::images[301]==55003 && fixture::images[302]==55003);
    assert(fixture::booleans[600] && fixture::booleans[700] && !fixture::booleans[701]);
    for(unsigned i=0;i<32;++i){assert(fixture::properties[(400+i)*100UL+3]==(i<3));assert(!fixture::properties[(4000+i*4+1)*100UL+1]);assert(!fixture::properties[(4000+i*4+2)*100UL+1]);}
    assert(!fixture::properties[(4000+2*4+1)*100UL+3] && !fixture::properties[(4000+2*4+2)*100UL+3]);
    bmw::Parcel requested(true);assert(!unavailable(app,requested));assert(child==0);
    const char* hidden[]={"NpmManager","NpmManagerPreview","ActiveSeating","SecurityMenu"};
    for(unsigned i=0;i<4;++i){npm::uicatalog::Catalog denied;row.id=hidden[i];row.kind=0;denied.rows.push_back(row);
        bool blocked=false;try{render(denied);}catch(const npm::Error&){blocked=true;}assert(blocked && fixture::strings[200]=="Android Auto");}
    data.rows.clear();render(data);for(unsigned i=0;i<32;++i)assert(!fixture::properties[(400+i)*100UL+3]);
    data.rows.resize(33);bool rejected=false;try{render(data);}catch(const npm::Error&){rejected=true;}assert(rejected);
    // HMI may reap child processes globally. A matching request-bound snapshot
    // remains usable; a previous request must never be displayed as fresh data.
    npm::uicatalog::Catalog snapshot;row.id="NbtAad";row.kind=0;snapshot.rows.push_back(row);
    request=std::string(32,'b');polling=true;failed=false;readerPending=true;readerDeadline=monotonic()+20000000000ULL;
    npm::atomicText(settings.file("ui-catalog"),npm::uicatalog::encode(snapshot,(unsigned)getpid(),request));
    child=123;waitMode=1;poll(0);assert(child==0 && !readerPending && fixture::strings[11]=="1 installed plugins");
    npm::atomicText(settings.file("ui-catalog"),npm::uicatalog::encode(snapshot,(unsigned)getpid(),std::string(32,'c')));
    readerPending=true;readerDeadline=monotonic()+20000000000ULL;child=123;poll(0);assert(readerPending && !failed);
    readerDeadline=1;poll(0);assert(!readerPending && failed && !polling && fixture::strings[11].find("timed out")!=std::string::npos);
    return 0;
}
'''
class HmiUiTests(unittest.TestCase):
 def test_inventory_rendering_keeps_settings_locked_and_hides_unused_rows(self):
    with tempfile.TemporaryDirectory() as temp:
        source=Path(temp)/'renderer.cpp';source.write_text(DRIVER);binary=Path(temp)/'renderer'
        root=Path(temp)/'fixture';(root/'var/opt/nbtpm').mkdir(parents=True,mode=0o700)
        subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT),str(source),'-lcrypto','-ldl','-o',str(binary)],check=True)
        subprocess.run([str(binary),str(root)],check=True,timeout=10)
if __name__=='__main__':unittest.main()
