"""Production unload-only DSI control flow with fake transport/lifecycle; no vendor code."""
from pathlib import Path
import subprocess,tempfile,unittest
import test_registered_start as shared

ROOT=Path(__file__).resolve().parents[1]
PREFIX=r'''
#define NBTPM_STORE_UNLOAD_HPP
#include "engine.hpp"
static unsigned begun=0,observed=0;
namespace npm {
class StoreUnload {
public:
 explicit StoreUnload(unsigned){}
 void begin(){++begun;assert(begun==1);}
 void observe(){++observed;fprintf(stderr,"OBSERVE=1\n");}
 void fields()const{}
};
}
'''
DRIVER=shared.DRIVER.replace('#define NBTPM_REGISTERED_CHECK','#define NBTPM_STORE_UNLOAD')
DRIVER=DRIVER.replace('#define main unused_target_entry','#include <assert.h>\n'+PREFIX+'\n#define main unused_target_entry')
DRIVER=DRIVER.replace('new npm::RegisteredStart(npm::Layout(fixture))','new npm::StoreUnload(123)')
DRIVER=DRIVER.replace('    unloadSendRc=unloadRequest();','    if(mode=="load-blocked"){assert(loadRequest()==-996);assert(!loadSubmitted && !unloadSubmitted);finish("permission_denied");}\n    unloadSendRc=unloadRequest();')
DRIVER=DRIVER.replace('    if(mode=="disconnect")','    if(mode=="duplicate"){assert(unloadRequest()!=0);assert(begun==1);}\n    if(mode=="disconnect")')

class StoreUnloadTransportTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
    cls.temp=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.temp.cleanup);folder=Path(cls.temp.name)
    source=folder/'transport.cpp';source.write_text(DRIVER);cls.binary=folder/'transport'
    subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT/'src'),str(source),'-lcrypto','-ldl','-lpthread','-o',str(cls.binary)],check=True)
 def invoke(self,mode):return subprocess.run([str(self.binary),'/unused-synthetic-root',mode],check=True,capture_output=True,text=True,timeout=10)
 def test_one_unload_then_observation_and_no_load_or_renewal(self):
    for mode in ['complete','duplicate']:
        result=self.invoke(mode);self.assertIn('status=complete\n',result.stdout);self.assertEqual(result.stderr.count('PLUGIN_REQUEST=unload'),1)
        self.assertNotIn('PLUGIN_REQUEST=load',result.stderr);self.assertIn('load_requests=0\n',result.stdout);self.assertIn('trial_renewed=0\n',result.stdout);self.assertEqual(result.stderr.count('OBSERVE=1'),1)
 def test_error_disconnect_and_wrong_handle_never_load_or_observe(self):
    for mode in ['unload-error','disconnect','wrong-handle']:
        result=self.invoke(mode);self.assertNotIn('status=complete\n',result.stdout);self.assertNotIn('PLUGIN_REQUEST=load',result.stderr);self.assertNotIn('OBSERVE=1',result.stderr)
 def test_even_direct_load_entry_is_rejected_without_a_request(self):
    result=self.invoke('load-blocked');self.assertIn('status=permission_denied\n',result.stdout);self.assertNotIn('PLUGIN_REQUEST=',result.stderr)

if __name__=='__main__':unittest.main()
