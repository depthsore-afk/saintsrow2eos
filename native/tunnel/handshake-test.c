#include "handshake.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    Handshake host = {.serial = 150}, guest = {.serial = 1200};
    uint8_t a[HELLO_BYTES], b[HELLO_BYTES];
    assert(make_hello(&host, 1, a) == HELLO_BYTES);
    assert(read_hello(&guest, 2, a, 3, 0) == NOT_HELLO);
    assert(read_hello(&guest, 1, a, sizeof a, 0) == WRONG_ROLE);
    a[3] = 1;
    assert(read_hello(&guest, 2, a, sizeof a, 0) == WRONG_VERSION);
    a[3] = 2;
    /* A one-way path never produces a confirmed echo. */
    for (unsigned i = 0; i < 50; i++) {
        make_hello(&host, 1, a);
        assert(read_hello(&guest, 2, a, sizeof a, i * 1000) == PROBING);
        make_hello(&guest, 2, b);
    }
    assert(read_hello(&host, 1, b, sizeof b, 50000) == CONFIRMED);
    assert(read_hello(&host, 1, b, sizeof b, 51000) == PROBING);
    make_hello(&host, 1, a);
    assert(read_hello(&guest, 2, a, sizeof a, 52000) == CONFIRMED);
    reset_hello(&guest);
    make_hello(&guest, 2, b);
    assert(read_hello(&guest, 2, a, sizeof a, 53000) == PROBING);
    /* Loss of every third probe in either direction and serial rollover. */
    host.serial = UINT32_MAX - 100;
    unsigned confirmations[2] = {0};
    for (unsigned i = 1; i <= 500; ++i) {
        make_hello(&host, 1, a);
        make_hello(&guest, 2, b);
        if (i % 3 != 1 && read_hello(&guest, 2, a, sizeof a, i * 1000) == CONFIRMED) ++confirmations[1];
        if (i % 3 != 0 && read_hello(&host, 1, b, sizeof b, i * 1000) == CONFIRMED) ++confirmations[0];
    }
    assert(confirmations[0] > 150 && confirmations[1] > 150);
    assert(read_hello(&host, 1, b, LEGACY_BYTES, 0) == PROBING && !host.legacy);
    reset_hello(&host);
    assert(read_hello(&host, 1, b, LEGACY_BYTES, 0) == PROBING);
    assert(make_hello(&host, 1, a) == LEGACY_BYTES);
    assert(read_hello(&host, 1, b, LEGACY_BYTES, 1000) == CONFIRMED);
    puts("Handshake tests passed");
}
