"""Module coverage/identity policy with synthetic read-only API snapshots; no process inspection."""
from pathlib import Path
import subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include "process_modules.hpp"
#include <assert.h>
using namespace npm::modules;
struct Fake {
    std::string mode;unsigned snapshots,identities,names;
    Fake(const char* m):mode(m),snapshots(0),identities(0),names(0){}
    Identity identity(){Identity i;i.pid=123;i.started=1000000000ULL;i.base=0x200000;if(mode=="restart" && identities)i.started++;++identities;return i;}
    std::string executable(){return mode=="wrong"?"/bin/other":"opt/hmi/bin/zipped/HmiMain3D";}
    std::vector<Segment> maps(){
        std::vector<Segment> out;Segment main;main.address=0x200000;main.size=4096;main.flags=1;main.elf=true;main.device=7;main.inode=10;out.push_back(main);
        Segment lib=main;lib.address=0x400000;lib.inode=mode=="inode" || mode=="nonelf"?99:20;if(mode=="nonelf")lib.elf=false;out.push_back(lib);
        Segment heap;heap.address=0x600000;heap.size=4096;out.push_back(heap);
        if(mode=="churn" && snapshots)out[1].address+=4096;
        if(mode=="anonymous" && snapshots)out.push_back(heap);
        if(mode=="overflow")out[0].size=0x100000000ULL;
        if(mode=="noelf")for(size_t i=0;i<out.size();++i)out[i].elf=false;
        if(mode=="order" && snapshots)std::reverse(out.begin(),out.end());
        if(mode=="too-many")out.resize(MaxMaps+1);
        ++snapshots;return out;
    }
    bool name(uint64_t address,std::string& name){++names;
        if(mode=="unresolved" && address==0x400000)return false;
        name=address==0x200000?"/opt/hmi/HmiMain3D":mode=="present"?"/fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/libNpmManager.so":"/lib/other.so";
        if(mode=="long")name=std::string(MaxPath+1,'a');
        if(mode=="control")name="/lib/unsafe\nname.so";
        return true;
    }
};
int main(int argc,char**argv){assert(argc==2);Fake api(argv[1]);
    try{
        Observation o=inspect(api,123,7,99);std::string mode=argv[1],state=presence(o);
        if(mode=="present" || mode=="inode" || mode=="nonelf")assert(state=="present");
        else if(mode=="unresolved" || mode=="long" || mode=="control" || mode=="churn" || mode=="restart" || mode=="noelf")assert(state=="unknown");
        else assert(state=="not_observed" && o.processStable && o.mapsStable && !o.first.unresolved && !o.second.unresolved);
        if(mode=="anonymous")assert(o.first.total!=o.second.total && o.mapsStable);
        if(mode=="inode" || mode=="nonelf")assert(o.first.inodeMatches && !o.first.pathMatches);
        if(mode=="present")assert(o.first.pathMatches && !o.first.inodeMatches);
        if(mode=="wrong" || mode=="overflow" || mode=="too-many")return 2;
        return 0;
    }catch(const npm::Error&){std::string mode=argv[1];return mode=="wrong" || mode=="overflow" || mode=="too-many"?0:3;}
}
'''
class ProcessModulesTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
    cls.temp=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.temp.cleanup);folder=Path(cls.temp.name)
    source=folder/'modules.cpp';source.write_text(DRIVER);cls.binary=folder/'modules'
    subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT/'src'),str(source),'-lcrypto','-o',str(cls.binary)],check=True)
 def run_mode(self,*modes):
    for mode in modes:
        with self.subTest(mode=mode):subprocess.run([str(self.binary),mode],check=True,timeout=5)
 def test_complete_stable_elf_coverage_and_order(self):self.run_mode('absent','order')
 def test_path_inode_and_nonelf_file_mapping_block_absence_claim(self):self.run_mode('present','inode','nonelf')
 def test_unresolved_or_unsafe_module_names_are_unknown(self):self.run_mode('unresolved','long','control')
 def test_process_or_elf_changes_are_unknown(self):self.run_mode('restart','churn','noelf')
 def test_anonymous_memory_churn_does_not_change_elf_coverage(self):self.run_mode('anonymous')
 def test_wrong_process_overflow_and_map_limits_fail_closed(self):self.run_mode('wrong','overflow','too-many')
if __name__=='__main__':unittest.main()
