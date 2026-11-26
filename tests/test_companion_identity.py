"""The production TLS wrapper creates a durable identity only for explicit installed enrollment."""
from pathlib import Path
from datetime import datetime, timezone
import subprocess, tempfile, unittest
ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include "tls_stream.h"
#include <assert.h>
#include <fstream>
#include <stdlib.h>
int main(int argc,char** argv){
 assert(argc==3);std::string cert,key,error;unsigned days=unsigned(atoi(argv[2]));
 bool ok=nbt_companion::CreateServerIdentity(cert,key,error,days);
 if(days==0 || days>3650){assert(!ok && cert.empty() && key.empty());return 0;}
 assert(ok && error.empty());std::ofstream c((std::string(argv[1])+".pem").c_str());c<<cert;c.close();
 std::ofstream k((std::string(argv[1])+".key").c_str());k<<key;return 0;
}
'''
class CompanionIdentityTests(unittest.TestCase):
 def test_temporary_and_installed_certificate_lifetimes(self):
    library=ROOT/'build/companion-tls/host/libnbt_companion_tls.a'
    self.assertTrue(library.is_file(),'Build tools/build_companion_tls.py --host first')
    with tempfile.TemporaryDirectory() as temp:
        root=Path(temp);source=root/'identity.cpp';source.write_text(DRIVER);binary=root/'identity'
        subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-I',str(ROOT/'companion'),str(source),str(library),'-o',str(binary)],check=True)
        for days in (1,3650):
            before=datetime.now(timezone.utc)
            target=root/str(days);subprocess.run([str(binary),str(target),str(days)],check=True,timeout=10)
            dates=subprocess.check_output(['openssl','x509','-in',str(target)+'.pem','-noout','-dates'],text=True).splitlines()
            parsed=[datetime.strptime(line.split('=',1)[1],'%b %d %H:%M:%S %Y %Z') for line in dates]
            self.assertEqual((parsed[1]-parsed[0]).days,days)
            self.assertGreaterEqual((before-parsed[0].replace(tzinfo=timezone.utc)).total_seconds(), 14*60)
            cert_public=subprocess.check_output(['openssl','x509','-in',str(target)+'.pem','-noout','-pubkey'])
            key_public=subprocess.check_output(['openssl','pkey','-in',str(target)+'.key','-pubout'])
            self.assertEqual(cert_public,key_public)
        for days in (0,3651):subprocess.run([str(binary),str(root/'invalid'),str(days)],check=True,timeout=10)
if __name__=='__main__':unittest.main()
