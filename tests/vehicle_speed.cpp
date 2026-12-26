#include "../src/vehicle_speed.hpp"
#include <cassert>
int main(){
    uint8_t p[34]={0};
    p[16]=5;p[18]=0x21;p[19]=6;p[20]=12;p[28]=2;p[32]=20;p[33]=128;
    uint16_t speed=0;
    assert(vehicle_speed::decode(p,sizeof p,speed) && speed==82*64);
    assert(!vehicle_speed::decode(p,33,speed));
    p[4]=2;p[8]=5;assert(!vehicle_speed::decode(p,sizeof p,speed));
    p[8]=0;p[32]=p[33]=255;assert(!vehicle_speed::decode(p,sizeof p,speed));
    p[32]=p[33]=0;p[20]=1;assert(!vehicle_speed::decode(p,sizeof p,speed));
}
