// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#pragma once
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <poll.h>
#include <fcntl.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <vector>

namespace vehicle_speed {
inline bool decode(const uint8_t* p,uint32_t len,uint16_t& speed){
    if(!p || len<34 || p[16]!=5 || p[17]!=0 || p[18]!=0x21 || p[19]!=6 ||
       p[20]!=12 || p[28]!=2 || p[29] || p[30] || p[31])return false;
    uint32_t tx,tag,value;
    memcpy(&tx,p,4);memcpy(&tag,p+4,4);memcpy(&value,p+8,4);
    if(tag==2 && ((value>=4 && value<=9) || (tx==1 && value>=19 && value<=21)))return false;
    speed=uint16_t(p[32])*256+p[33];
    return speed<=400*64;
}
#ifdef __QNX__
namespace {
const uint32_t kMaxPayload=16384;
#include "dsi_client.inc"
// The library owns its callback thread for the process lifetime. No HMI
// callbacks, MOST commands or controller registrations are needed here.
void attached(Client* client){
    std::vector<uint8_t> name;
    Client::putString(name,"VehicleData");
    if(client->send(15,name))client->notify(0x80000001u);
}
void data(Client*,uint32_t,uint32_t id,const uint8_t* p,uint32_t n){
    uint16_t speed;
    if(id!=0x80000001u || !decode(p,n,speed))return;
    static uint64_t previous=0;
    timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return;
    uint64_t now=uint64_t(t.tv_sec)*1000+t.tv_nsec/1000000;
    if(now-previous<100)return;
    previous=now;
    if(write(3,&speed,sizeof speed)<0 && errno!=EAGAIN && errno!=EINTR)_exit(0);
}
}
inline void run(){
    if(fcntl(3,F_SETFL,O_NONBLOCK)<0)_exit(2);
    Client client;
    if(!client.open(attached,data,NULL,"DSYSMOSTServer","MOSTSubSystem",4,5))_exit(3);
    pollfd channel={3,0,0};
    while(poll(&channel,1,-1)<0 && errno==EINTR){}
    _exit(0);
}
#endif
}
