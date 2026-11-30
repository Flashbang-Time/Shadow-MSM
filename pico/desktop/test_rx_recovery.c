// SPDX-License-Identifier: GPL-3.0-only
#ifdef NDEBUG
#error Tests require assertions
#endif
#include "rx_recovery.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    struct desktop_rx_watch w={0};
    /* Seeking a start bit may wait indefinitely, including with CMD low. */
    for(unsigned pc=0;pc<4;pc++) {
        assert(!desktop_rx_stalled(&w,100,pc,false,false));
        assert(!desktop_rx_stalled(&w,1000000,pc,false,false));
    }
    assert(!desktop_rx_stalled(&w,100,4,false,false));
    assert(!desktop_rx_stalled(&w,5099,20,false,false));
    assert(desktop_rx_stalled(&w,5100,20,false,false));
    assert(!w.partial);
    /* Completion/rearming, active TX and pending final IRQ cannot be reset. */
    assert(!desktop_rx_stalled(&w,6000,18,false,false));
    assert(!desktop_rx_stalled(&w,12000,25,false,true));
    assert(!w.partial);
    assert(!desktop_rx_stalled(&w,13000,4,false,false));
    assert(!desktop_rx_stalled(&w,20000,20,true,false));
    assert(!w.partial);
    assert(!desktop_rx_stalled(&w,21000,18,false,false));
    assert(!desktop_rx_stalled(&w,21010,2,false,false));
    assert(!desktop_rx_stalled(&w,30000,18,false,false));
    assert(!desktop_rx_stalled(&w,30120,25,false,true));
    /* Unsigned timer wrap does not disable the deadline or trigger early. */
    assert(!desktop_rx_stalled(&w,UINT32_MAX-2000,4,false,false));
    assert(!desktop_rx_stalled(&w,2000,20,false,false));
    assert(desktop_rx_stalled(&w,3000,20,false,false));
    puts("PASS: partial RX timeout, idle wait, TX/final-IRQ exclusion and timer wrap");
    return 0;
}
