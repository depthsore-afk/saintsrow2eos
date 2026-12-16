#pragma once
#include <stdint.h>
#include <string.h>

/* Protocol 2 peers originally sent just the first five bytes. Updated peers
 * echo a recent probe number so one-way delivery cannot signal readiness.
 * EOS authenticates the peer. These numbers only establish freshness. */
enum { LEGACY_BYTES = 5, HELLO_BYTES = 13 };
typedef struct {
    uint32_t serial, remote;
    unsigned outstanding;
    uint64_t legacy_since;
    int legacy;
} Handshake;
typedef enum { NOT_HELLO, WRONG_VERSION, WRONG_ROLE, PROBING, CONFIRMED } HelloResult;

static void reset_hello(Handshake *h)
{
    uint32_t next = h->serial + 16;
    memset(h, 0, sizeof *h);
    h->serial = next;
}

static unsigned make_hello(Handshake *h, unsigned side, uint8_t *out)
{
    memcpy(out, "SR2\x02", 4);
    out[4] = (uint8_t)side;
    if (h->legacy) return LEGACY_BYTES;
    if (!++h->serial) ++h->serial;
    if (h->outstanding < 4) ++h->outstanding;
    memcpy(out + 5, &h->serial, 4);
    memcpy(out + 9, &h->remote, 4);
    return HELLO_BYTES;
}

static HelloResult read_hello(Handshake *h, unsigned side, const uint8_t *data,
                              unsigned size, uint64_t now)
{
    if ((size != HELLO_BYTES && size != LEGACY_BYTES) || memcmp(data, "SR2", 3)) return NOT_HELLO;
    if (data[3] != 2) return WRONG_VERSION;
    if (data[4] != 3 - side) return WRONG_ROLE;
    if (size == LEGACY_BYTES) {
        if (h->remote) return PROBING;
        if (!h->legacy) {
            h->legacy = 1;
            h->legacy_since = now;
        }
        return now - h->legacy_since >= 500 ? CONFIRMED : PROBING;
    }
    uint32_t echo, remote;
    memcpy(&remote, data + 5, 4);
    memcpy(&echo, data + 9, 4);
    if (!remote) return PROBING;
    h->legacy = 0;
    h->remote = remote;
    uint32_t age = h->serial - echo;
    if (!echo || age >= h->outstanding) return PROBING;
    h->outstanding = age; /* A duplicate echo is not another round trip. */
    return CONFIRMED;
}
