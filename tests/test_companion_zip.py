"""Exercise bounded ZIP parsing on actual stored/deflated bytes; never execute members."""
from pathlib import Path
import hashlib,io,stat,struct,subprocess,tempfile,unittest,zipfile,warnings
ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include "companion/zip.hpp"
#include <iostream>
struct Sink {SHA256_CTX c;Sink(){SHA256_Init(&c);}void write(const void* p,unsigned n){SHA256_Update(&c,p,n);}std::string finish(){unsigned char d[32];SHA256_Final(d,&c);char h[65];for(unsigned i=0;i<32;++i)sprintf(h+i*2,"%02x",d[i]);return h;}};
int main(int argc,char** argv){if(argc!=2)return 2;try{npmcompanion::FlatZip z(argv[1]);for(size_t i=0;i<z.entries().size();++i){Sink s;z.stream(z.entries()[i],s);std::cout<<z.entries()[i].name<<" "<<s.finish()<<"\n";}return 0;}catch(const std::exception& e){std::cerr<<e.what();return 1;}}
'''
class CompanionZipTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
  cls.build=tempfile.TemporaryDirectory();cls.addClassCleanup(cls.build.cleanup);root=Path(cls.build.name);src=root/'zip.cpp';src.write_text(DRIVER);cls.binary=root/'zip'
  subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT),str(src),'-lz','-lcrypto','-o',str(cls.binary)],check=True)
 def archive(self,names=None,compression=zipfile.ZIP_DEFLATED):
  output=io.BytesIO()
  with warnings.catch_warnings():
   warnings.simplefilter('ignore')
   with zipfile.ZipFile(output,'w',compression=compression) as z:
    for name,data in names or [('package.npm',b'valid manifest'),('NpmTest.xml',b'a'*100000)]:z.writestr(name,data)
  return output.getvalue()
 def run_zip(self,data,accept):
  with tempfile.TemporaryDirectory() as temp:
   p=Path(temp)/'archive';p.write_bytes(data);p.chmod(0o600)
   result=subprocess.run([str(self.binary),str(p)],capture_output=True,text=True,timeout=10)
   self.assertEqual(result.returncode,0 if accept else 1,result.stderr);return result.stdout
 def test_stored_and_streamed_deflate_preserve_bytes(self):
  for compression in [zipfile.ZIP_STORED,zipfile.ZIP_DEFLATED]:
   result=self.run_zip(self.archive(compression=compression),True)
   self.assertIn('NpmTest.xml '+hashlib.sha256(b'a'*100000).hexdigest(),result)
 def test_paths_duplicates_scripts_and_links_are_refused(self):
  for name in ['../escape','sub/file','/absolute','.secret','hook.sh','hmiplugins']:
   with self.subTest(name=name):self.run_zip(self.archive([(name,b'x')]),False)
  self.run_zip(self.archive([('same',b'a'),('same',b'b')]),False)
  output=io.BytesIO()
  with zipfile.ZipFile(output,'w') as z:
   info=zipfile.ZipInfo('link');info.create_system=3;info.external_attr=(stat.S_IFLNK|0o777)<<16;z.writestr(info,'/etc/passwd')
  self.run_zip(output.getvalue(),False)
 def test_crc_headers_comments_and_hidden_data_are_refused(self):
  raw=self.archive(compression=zipfile.ZIP_STORED)
  modified=bytearray(raw);modified[30+len('package.npm')]^=1;self.run_zip(modified,False)
  self.run_zip(raw+b'extra',False)
  modified=bytearray(raw);modified[-2:]=b'\x01\x00';modified+=b'x';self.run_zip(modified,False)
  modified=bytearray(raw);struct.pack_into('<H',modified,6,8);self.run_zip(modified,False)
  self.run_zip(b'prefix'+raw,False)
if __name__=='__main__':unittest.main()
