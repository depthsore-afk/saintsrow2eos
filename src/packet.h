#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Wintun supplies raw IPv4, including individual IP fragments. */
#define BRIDGE_MTU 1500
static int bridge_packet(const uint8_t *p, size_t n, unsigned source, unsigned target)
{
    if (n < 20 || n > BRIDGE_MTU || (p[0] >> 4) != 4) return 0;
    unsigned header = (p[0] & 15u) * 4;
    /* The tunnel carries plain IPv4. Exclude routing options before local injection. */
    if (header != 20 || (size_t)(p[2] * 256u + p[3]) != n) return 0;
    if (p[9] != 17 && p[9] != 1) return 0; /* game UDP and diagnostic ICMP */
    uint8_t subnet[] = {10, 203, 72};
    if (memcmp(p + 12, subnet, 3) || p[15] != source) return 0;
    return (!memcmp(p + 16, subnet, 3) && (p[19] == target || p[19] == 3))
        || !memcmp(p + 16, "\xff\xff\xff\xff", 4);
}

/* Channel 1 carries two reliable, ordered pieces of one large IP packet. */
#define FRAGMENT_DATA 1100
#define FRAGMENT_HEADER 5
typedef struct {
    uint8_t bytes[BRIDGE_MTU];
    uint32_t sequence;
    int pending;
    uint64_t started;
} Assembly;

static size_t assemble(Assembly *a, const uint8_t *frame, size_t size, uint64_t now)
{
    int pending = a->pending;
    a->pending = 0; /* Ordered stream: any intervening frame invalidates the first piece. */
    if (size <= FRAGMENT_HEADER) return 0;
    uint32_t sequence;
    memcpy(&sequence, frame+1, sizeof sequence);
    size_t n=size-FRAGMENT_HEADER;
    if (frame[0]==0 && n==FRAGMENT_DATA) {
        memcpy(a->bytes, frame+FRAGMENT_HEADER, n);
        a->sequence=sequence;
        a->pending=1;
        a->started=now;
    } else if (frame[0]==1 && pending && now - a->started <= 5000 &&
               sequence==a->sequence && n<=BRIDGE_MTU-FRAGMENT_DATA) {
        memcpy(a->bytes+FRAGMENT_DATA, frame+FRAGMENT_HEADER, n);
        return FRAGMENT_DATA+n;
    }
    return 0;
}
