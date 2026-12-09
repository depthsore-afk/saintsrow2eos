#include "packet.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    uint8_t p[BRIDGE_MTU+1] = {0x45,0,0,28};
    p[9] = 17;
    uint8_t ips[] = {10,203,72,2, 10,203,72,1};
    memcpy(p+12, ips, 8);
    assert(bridge_packet(p,28,2,1));
    assert(!bridge_packet(p,28,1,2));
    p[19]=3;
    assert(bridge_packet(p,28,2,1));
    memset(p+16,255,4);
    assert(bridge_packet(p,28,2,1));
    p[18]=0;
    assert(!bridge_packet(p,28,2,1));
    memcpy(p+12,ips,8);
    p[3]=27;
    assert(!bridge_packet(p,28,2,1));
    p[3]=28;
    p[0]=0x46;
    assert(!bridge_packet(p,28,2,1));
    p[0]=0x4f;
    assert(!bridge_packet(p,28,2,1));
    p[0]=0x45;
    p[9]=6;
    assert(!bridge_packet(p,28,2,1));
    p[9]=1;
    assert(bridge_packet(p,28,2,1));
    assert(!bridge_packet(p,0,2,1));
    p[2]=BRIDGE_MTU/256;
    p[3]=BRIDGE_MTU%256;
    assert(bridge_packet(p,BRIDGE_MTU,2,1));
    assert(!bridge_packet(p,BRIDGE_MTU+1,2,1));
    puts("Packet tests passed");
}
