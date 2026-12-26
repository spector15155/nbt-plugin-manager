"""Exercise production GAP state with simulated elapsed time, and real notification waits."""
from pathlib import Path
import tempfile, subprocess, unittest

ROOT=Path(__file__).resolve().parents[1]
DRIVER=r"""
#include "gap_service_state.hpp"
#include "gap_wake.hpp"
#include "car_dial.hpp"
#include <cassert>
#include <pthread.h>
#include <time.h>
using namespace npm_companion;
static long long millis(){
    struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1000LL+t.tv_nsec/1000000;
}
static void* notify(void* arg){
    usleep(30000);static_cast<GapWake*>(arg)->notify();return 0;
}
int main(){
    GapServiceState state;
    assert(state.begin(0,"") && state.registrationResult(true,100));
    const std::string first="10:11:12:13:14:15",second="10:11:12:13:14:16";
    assert(state.event(kGapServiceRequest,first,kDebugServiceName,200));
    std::vector<NodeIdentity> nodes;
    nodes.push_back(NodeIdentity("/dev/btspp1",12,34));
    for(unsigned hour=1;hour<=24;hour++){
        uint64_t now=hour*3600000ULL;
        assert(state.timeout(now) && state.state()==Waiting);
        assert(state.event(kGapServiceRequest,first,"HFP",now));
        assert(!state.waitingForNode());
        assert(state.event(kGapServiceRequest,second,kDebugServiceName,now+1));
        assert(state.event(kGapServiceRequestError,first,kDebugServiceName,now+2));
        assert(state.event(kGapServiceRequestComplete,second,kDebugServiceName,now+3));
        assert(state.waitingForNode());
        assert(state.observeNodes(nodes,now+20));
        Candidate result;
        assert(state.takeCandidate(result) && result.address==normalizeAddress(second));
        state.discardCandidate();
        assert(state.event(kGapServiceRequest,first,kDebugServiceName,now+21));
        assert(state.event(kGapServiceRequestComplete,first,kDebugServiceName,now+22));
        assert(state.observeNodes(nodes,now+5000));
        assert(!state.waitingForNode() && !state.takeCandidate(result));
    }
    const char* mac="AA:BB:CC:DD:EE:FF";
    const uint8_t listed[]={0,0,0,0,18,0,0,0,'A','A',':','B','B',':','C','C',':','D','D',':','E','E',':','F','F',0,0,0,
        1,0,0,0,14,0,0,0,'N','b','t','S','t','o','r','e','D','e','b','u','g',0};
    assert(advertisedStore(listed,sizeof(listed),mac)=="NbtStoreDebug");
    assert(advertisedStore(listed,sizeof(listed)-1,mac).empty());
    assert(advertisedStore(listed,sizeof(listed),"11:22:33:44:55:66").empty());
    std::vector<SeenPhone> devices;
    SeenPhone phone;phone.address=mac;phone.connection=2;
    assert(!singleStoreTarget(devices,mac));
    devices.push_back(phone);assert(singleStoreTarget(devices,mac));
    assert(!singleStoreTarget(devices,"11:22:33:44:55:66"));
    phone.address="11:22:33:44:55:66";devices.push_back(phone);
    assert(!singleStoreTarget(devices,mac));
    GapWake wake;assert(wake.writer()>=0);
    wake.notify();long long start=millis();wake.wait(-1);assert(millis()-start<1000);
    pthread_t thread;assert(!pthread_create(&thread,0,notify,&wake));
    start=millis();wake.wait(-1);assert(millis()-start<1000);pthread_join(thread,0);
    start=millis();wake.wait(60);assert(millis()-start>=45);
    return carDialSelfCheck();
}
"""
class GapLongIdleTest(unittest.TestCase):
    def test_no_background_dial(self):
        gap=(ROOT/'companion/gap_service.cpp').read_text()
        agent=(ROOT/'companion/agent.cpp').read_text()
        self.assertIn("gap.releaseCarLink(reconnect)",agent)
        self.assertIn("reconnect=authenticated && persistent",agent)
        self.assertIn("authenticated && (impl_->registered || impl_->state.state()==DialReady)",gap)
        self.assertIn("impl_->dialNotBefore=std::max(now+1500,impl_->nextDial)",gap)
        self.assertNotIn("nextPresencePoll",gap)
        self.assertIn("c->notify(kInfDeviceListChanged)",gap)
        self.assertNotIn("retryUntil",gap)
        self.assertIn("singleStoreTarget(connected,dialAddress)",gap)
        self.assertIn("singleStoreTarget(phones,dialAddress)",gap)
        self.assertIn("!persistent && gap.nextCandidate",agent)
        self.assertIn("guard.storeOnly=persistent",agent)
        self.assertIn("advertisedStore(payload,len,dialAddress)",gap)
        self.assertNotIn("phones.front()",gap)
        self.assertNotIn("bt-presence-",agent)
        self.assertIn("gap.waitForWork(persistent?-1:",agent)
        self.assertIn("isConnectedPhone(phones,dialAddress)",gap)
    def test_long_idle_and_wake(self):
        with tempfile.TemporaryDirectory() as work:
            driver=Path(work)/'driver.cpp'
            driver.write_text(DRIVER)
            target=Path(work)/'test'
            subprocess.run(['g++','-std=c++98','-Wall','-Werror','-pthread','-I',str(ROOT/'companion'),str(driver),'-o',str(target)],check=True)
            subprocess.run([str(target)],check=True,timeout=10)

    def test_named_callback_requires_same_single_phone(self):
        source=r"""
#include "gap_service.cpp"
#include <cassert>
using namespace npm_companion;
int main(){
    const char* mac="AA:BB:CC:DD:EE:FF";
    {
        GapService::Impl state;
        state.registered=true;state.storeOnly=true;state.initialDiscovery=false;
        Client client;client.owner=&state;
        const char* names[]={"HFP","A2DP","DUN"};
        for(unsigned n=0;n<3;++n){
            std::vector<uint8_t> v;
            Client::putString(v,"paired");Client::putString(v,mac);Client::putString(v,names[n]);
            Client::putU32(v,0);
            GapService::Impl::data(&client,0x204,kGapServiceRequest,&v[0],v.size());
            if(n<2)assert(!state.knockUntil);
        }
        assert(state.knockUntil && state.dialAddress==mac && state.dialService==kStoreServiceName);
        assert(state.dialPhase==GapService::Impl::DialIdle && !state.dialBusy);
    }
    {
        GapService::Impl state;
        state.registered=true;state.storeOnly=true;state.initialDiscovery=false;
        SeenPhone phone;phone.address=mac;phone.connection=2;
        state.connected.push_back(phone);
        state.serialWake("11:22:33:44:55:66",1);assert(!state.knockUntil);
        state.serialWake(mac,1);assert(state.dialPhase==GapService::Impl::DialServices);
        state.finishServiceLookup("",1000);
        assert(!state.knockUntil && !state.requireSolePeer);
        state.serialWake(mac,6000);state.finishServiceLookup(kStoreServiceName,7000);
        assert(state.knockUntil && state.dialService==kStoreServiceName);
    }
    {
        GapService::Impl state;
        state.registered=true;state.storeOnly=true;state.initialDiscovery=false;
        state.authenticatedPeer=mac;state.nextDial=5000;
        state.serialWake(mac,1500);
        assert(state.knockUntil && state.dialNotBefore==5000 && state.dialService==kStoreServiceName);
        state.serialWake(mac,1600);assert(state.queuedPeer.empty());
        state.dialBusy=true;state.serialWake(mac,6000);
        assert(state.queuedPeer==mac);
    }
    for(unsigned count=1;count<=2;++count){
        GapService::Impl gap;
        SeenPhone phone;phone.address=mac;phone.connection=2;
        gap.connected.push_back(phone);
        gap.inspectServices(gap.connected,1);
        gap.finishServiceLookup("",2);
        assert(gap.requireSolePeer && gap.dialService==kStoreServiceName);
        assert(gap.knockUntil>2);
        gap.dialPhase=GapService::Impl::DialDevices;gap.dialBusy=true;
        std::vector<uint8_t> v;
        Client::putU32(v,0);Client::putU32(v,0);Client::putU32(v,count);
        Client::putString(v,mac);
        if(count==2)Client::putString(v,"11:22:33:44:55:66");
        Client::putU32(v,0);
        Client::putU32(v,count);for(unsigned i=0;i<count;++i)Client::putU32(v,7);
        Client::putU32(v,count);for(unsigned i=0;i<count;++i)Client::putU32(v,2);
        assert(gap.onCarMessage(0x200,kRspDeviceListGet,&v[0],v.size()));
        assert((gap.dialPhase==GapService::Impl::DialConnect)==(count==1));
        gap.inspectServices(gap.connected,3);gap.finishServiceLookup("",4);
        assert(!gap.requireSolePeer);
    }
}
"""
        with tempfile.TemporaryDirectory() as work:
            driver=Path(work)/'callback.cpp'
            driver.write_text(source)
            target=Path(work)/'callback'
            subprocess.run(['g++','-std=c++98','-fno-access-control','-pthread','-I',str(ROOT/'companion'),str(driver),'-ldl','-o',str(target)],check=True)
            subprocess.run([str(target)],check=True,timeout=10)
