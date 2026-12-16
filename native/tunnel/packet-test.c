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
    Assembly pair = {0};
    uint8_t frame[FRAGMENT_HEADER + FRAGMENT_DATA] = {0};
    frame[0] = 1;
    assert(assemble(&pair, frame, FRAGMENT_HEADER + 1, 0) == 0);
    frame[0] = 0;
    frame[FRAGMENT_HEADER] = 42;
    assert(assemble(&pair, frame, sizeof frame, 0) == 0 && pair.pending);
    frame[0] = 1;
    frame[1] = 1;
    assert(assemble(&pair, frame, FRAGMENT_HEADER + 1, 0) == 0);
    frame[1] = 0;
    assert(assemble(&pair, frame, sizeof frame, 0) == 0);
    assert(!pair.pending);
    frame[0] = 0;
    assert(assemble(&pair, frame, sizeof frame, 1) == 0 && pair.pending);
    frame[0] = 1;
    assert(assemble(&pair, frame, FRAGMENT_HEADER + 1, 5500) == 0 && !pair.pending);
    frame[0] = 0;
    assert(assemble(&pair, frame, sizeof frame, 0) == 0 && pair.pending);
    frame[0] = 1;
    frame[FRAGMENT_HEADER] = 17;
    assert(assemble(&pair, frame, FRAGMENT_HEADER + BRIDGE_MTU - FRAGMENT_DATA, 0) == BRIDGE_MTU);
    assert(pair.bytes[0] == 42 && pair.bytes[FRAGMENT_DATA] == 17 && !pair.pending);
    assert(assemble(&pair, frame, FRAGMENT_HEADER + 1, 0) == 0);
    puts("Packet and fragment tests passed");
}
