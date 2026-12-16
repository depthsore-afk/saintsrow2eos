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

/* Channel 1 retains the original two-part wire format. Unordered delivery
 * requires independent, bounded slots so a lost piece cannot stall the next IP. */
#define FRAGMENT_DATA 1100
#define FRAGMENT_HEADER 5
#define FRAGMENT_SLOTS 32
#define FRAGMENT_TTL 1000
typedef struct {
    uint8_t bytes[BRIDGE_MTU];
    uint32_t sequence;
    uint64_t started;
    size_t tail;
    unsigned mask;
} FragmentSlot;

typedef struct {
    FragmentSlot slots[FRAGMENT_SLOTS];
    const uint8_t *bytes;
} Assembly;

static size_t assemble(Assembly *a, const uint8_t *frame, size_t size, uint64_t now)
{
    a->bytes = NULL;
    if (size <= FRAGMENT_HEADER || frame[0] > 1) return 0;
    size_t n = size - FRAGMENT_HEADER;
    if (frame[0] ? n > BRIDGE_MTU-FRAGMENT_DATA : n != FRAGMENT_DATA) return 0;
    uint32_t sequence;
    memcpy(&sequence, frame+1, sizeof sequence);
    FragmentSlot *slot = &a->slots[sequence % FRAGMENT_SLOTS];
    if (!slot->mask || now - slot->started > FRAGMENT_TTL || slot->sequence != sequence) {
        /* Ignore older collisions while a newer sequence is still live. */
        if (slot->mask && now - slot->started <= FRAGMENT_TTL &&
            sequence - slot->sequence >= UINT32_C(0x80000000)) return 0;
        slot->started = now;
        slot->sequence = sequence;
        slot->mask = 0;
    }
    unsigned bit = 1u << frame[0];
    if (slot->mask & bit) return 0;
    memcpy(slot->bytes + frame[0]*FRAGMENT_DATA, frame+FRAGMENT_HEADER, n);
    if (frame[0]) slot->tail = n;
    slot->mask |= bit;
    if (slot->mask != 3) return 0;
    a->bytes = slot->bytes;
    return FRAGMENT_DATA + slot->tail;
}
