"""Private RAM metadata policy; exact claim/content integration lives in test_store_install."""
from pathlib import Path
import subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
DRIVER=r'''
#include "ram_payload.hpp"
#include <assert.h>
int main(){
    struct stat s;memset(&s,0,sizeof(s));s.st_mode=S_IFREG|0600;s.st_uid=geteuid();s.st_nlink=0;s.st_size=100;
    assert(npm::privateRamStat(s,100));s.st_nlink=1;assert(npm::privateRamStat(s,100));
    s.st_nlink=2;assert(npm::privateRamStat(s,100));
    struct stat opened=s;opened.st_nlink=3;assert(npm::sameRamStat(s,opened));
    opened.st_ino++;assert(!npm::sameRamStat(s,opened));s.st_nlink=1;
    s.st_mode=S_IFREG|0644;assert(!npm::privateRamStat(s,100));s.st_mode=S_IFREG|0600;
    s.st_uid=geteuid()+1;assert(!npm::privateRamStat(s,100));s.st_uid=geteuid();
    s.st_mode=S_IFLNK|0600;assert(!npm::privateRamStat(s,100));s.st_mode=S_IFCHR|0600;assert(!npm::privateRamStat(s,100));
    s.st_mode=S_IFREG|0600;assert(!npm::privateRamStat(s,99));assert(!npm::privateRamStat(s,0));assert(!npm::privateRamStat(s,2*1024*1024));
    try{npm::privateRamRead("/tmp/not-a-payload",100);return 2;}catch(const npm::Error&){}
    return 0;
}
'''
class RamPayloadTests(unittest.TestCase):
 def test_private_ram_metadata_reference_changes_and_path_scope(self):
    with tempfile.TemporaryDirectory() as temp:
        p=Path(temp);source=p/'ram.cpp';source.write_text(DRIVER);binary=p/'ram'
        subprocess.run(['g++','-std=c++98','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations','-I',str(ROOT/'src'),str(source),'-lcrypto','-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True)
if __name__=='__main__':unittest.main()
