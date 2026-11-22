"""Host validation for companion nbtpkg headers against AA sample and negatives."""
from pathlib import Path
import hashlib,io,json,os,stat,struct,subprocess,tempfile,unittest,zipfile

ROOT=Path(__file__).resolve().parents[1]
AA=Path(os.environ.get('NBTPKG_AA_SAMPLE',str(ROOT/'tests/fixtures/aa-1.9.117.nbtpkg')))

DRIVER=r'''
#include <unistd.h>
inline void fixtureSync(){}
#define sync fixtureSync
#include "companion/nbtpkg_manifest.hpp"
#include <iostream>
int main(int argc,char** argv){
  if(argc!=2) return 2;
  try{
    npmcompanion::NbtpkgPlan plan=npmcompanion::validateNbtpkgArchive(argv[1]);
    std::cout<<plan.id<<"\n"<<plan.version<<"\n"<<plan.placements.size()<<"\n"<<plan.serialServices.size()<<"\n"<<plan.reboot<<"\n";
    return 0;
  }catch(const std::exception& e){ std::cerr<<e.what(); return 1; }
}
'''

def sha256(data:bytes)->str: return hashlib.sha256(data).hexdigest()

def store_zip(members):
    out=io.BytesIO()
    with zipfile.ZipFile(out,'w',compression=zipfile.ZIP_STORED) as z:
        for name,data in members:
            info=zipfile.ZipInfo(name); info.compress_type=zipfile.ZIP_STORED; info.file_size=len(data)
            info.external_attr=(0o100644<<16)
            z.writestr(info,data)
    return out.getvalue()

def write_private(path:Path,data:bytes):
    path.write_bytes(data)
    path.chmod(0o600)

class NbtpkgArchiveTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.have_gxx=False
        try:
            cls.gxx=subprocess.run(['g++','--version'],capture_output=True)
            cls.have_gxx=cls.gxx.returncode==0
        except FileNotFoundError:
            return
        if not cls.have_gxx: return
        cls.build=tempfile.TemporaryDirectory(); cls.addClassCleanup(cls.build.cleanup)
        src=Path(cls.build.name)/'nbtpkg.cpp'; src.write_text(DRIVER)
        cls.binary=Path(cls.build.name)/'nbtpkg'
        subprocess.run(['g++','-std=c++98','-DNBTPM_HOST','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT),str(src),'-lz','-lcrypto','-o',str(cls.binary)],check=True)

    def run_validate(self,data,accept):
        if not self.have_gxx:
            self.skipTest('g++ unavailable')
        with tempfile.TemporaryDirectory() as temp:
            # Unix-style private tree under /tmp when available.
            base=Path('/tmp') if Path('/tmp').is_dir() else Path(temp)
            folder=Path(tempfile.mkdtemp(prefix='nbtpkg-',dir=str(base)))
            try:
                archive=folder/'package.nbtpkg'
                write_private(archive,data)
                result=subprocess.run([str(self.binary),str(archive)],capture_output=True,text=True,timeout=30)
                self.assertEqual(result.returncode,0 if accept else 1,result.stderr)
                return result.stdout
            finally:
                for child in folder.iterdir(): child.unlink(missing_ok=True)
                folder.rmdir()

    def test_aa_sample_plan(self):
        if not AA.is_file():
            self.skipTest('AA sample missing')
        data=AA.read_bytes()
        if self.have_gxx:
            out=self.run_validate(data,True)
            self.assertIn('com.github.sq00ky.android-auto',out)
            self.assertIn('1.9.117',out)
            self.assertIn('hmi-restart',out)
        # Python-side structural assertions always run.
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            self.assertEqual(z.namelist()[0],'manifest.json')
            manifest=json.loads(z.read('manifest.json'))
            self.assertEqual(manifest['id'],'com.github.sq00ky.android-auto')
            self.assertEqual(manifest['install']['reboot'],'hmi-restart')
            self.assertTrue(manifest['install']['serialServices'])
            self.assertFalse(manifest['install'].get('hooks'))

    def test_hooks_refused(self):
        payload=b'hello'
        digest=sha256(payload)
        manifest={
            'manifestVersion':1,'id':'com.example.hooks','name':'Hooks','version':'1.0.0',
            'contents':[{'path':'payload/bin/x','size':len(payload),'sha256':digest}],
            'install':{'files':[{'src':'payload/bin/x','dest':'${app}/bin/x','mode':'0755'}],
                       'hooks':{'postInstall':{'script':'scripts/x.sh'}}}
        }
        data=store_zip([('manifest.json',json.dumps(manifest).encode()),('payload/bin/x',payload)])
        if self.have_gxx:
            self.run_validate(data,False)
        self.assertIn(b'hooks',data)

    def test_absolute_dest_refused(self):
        payload=b'hello'
        digest=sha256(payload)
        manifest={
            'manifestVersion':1,'id':'com.example.abs','name':'Abs','version':'1.0.0',
            'contents':[{'path':'payload/bin/x','size':len(payload),'sha256':digest}],
            'install':{'files':[{'src':'payload/bin/x','dest':'/fs/sda0/opt/aa/x','mode':'0755'}]}
        }
        data=store_zip([('manifest.json',json.dumps(manifest).encode()),('payload/bin/x',payload)])
        if self.have_gxx:
            self.run_validate(data,False)

    def test_content_mismatch_refused(self):
        payload=b'hello'
        manifest={
            'manifestVersion':1,'id':'com.example.badhash','name':'Bad','version':'1.0.0',
            'contents':[{'path':'payload/bin/x','size':len(payload),'sha256':sha256(b'other')}],
            'install':{'files':[{'src':'payload/bin/x','dest':'${app}/bin/x','mode':'0755'}]}
        }
        data=store_zip([('manifest.json',json.dumps(manifest).encode()),('payload/bin/x',payload)])
        if self.have_gxx:
            self.run_validate(data,False)

if __name__=='__main__':
    unittest.main()
