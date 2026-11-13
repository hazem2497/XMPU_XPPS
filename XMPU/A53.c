
/* ZCU102 A53 standalone, without Bao. One before/after probe per boot.
 * R5F0 controls the phase using a separate, unprotected DDR handshake page.
 * Denied access may cause a synchronous abort; R5F0 continues logging.
 */

#include "xil_printf.h"
#include "xil_io.h"
#include "xil_cache.h"
#include "sleep.h"
#include "common.h"


int main(void)
{
    xil_printf("\r\n=== A53: BEFORE / AFTER ACCESS PROBE ===\r\n");

    /* Ensures the handshake and protected DDR read reach external memory.
     * Confirm MMU mappings translate to the intended physical addresses.
     */
    Xil_DCacheDisable();

    DemoControl *c = DEMO_CTRL;

    xil_printf("Waiting for R5F0 baseline-ready flag...\r\n");

    while (c->stage != ST_BASELINE_READY)
    {
        xil_printf("A53: Waiting for baseline, flag = %lu\r\n", (unsigned long)c->stage);
        sleep(1);
    }


    /* PHASE 1: Read before protection */

    u32 addr = c->probe_addr;

    xil_printf("PHASE 1: reading %08lx BEFORE protection\r\n", (unsigned long)addr);

    u32 before = Xil_In32(addr);

    c->baseline_value = before;
    c->stage = ST_BASELINE_DONE;

    xil_printf("A53 baseline read = %08lx\r\n", (unsigned long)before);


    /* Wait for R5F0 to configure XMPU/XPPU protection */

    while (c->stage != ST_PROTECTED_READY && c->stage != ST_SKIPPED)
    {
        xil_printf("A53: Waiting for protection, flag = %lu\r\n", (unsigned long)c->stage);
        sleep(1);
    }


    if (c->stage == ST_SKIPPED)
    {
        xil_printf("R5F0 did not apply a verified restriction. Skipping negative probe.\r\n");

        while (1)
        {
            sleep(2);
        }
    }


    /* PHASE 2: Attempt the same read after protection */

    xil_printf("PHASE 2: reading SAME address %08lx AFTER protection\r\n", (unsigned long)addr);

    c->stage = ST_PROBE_STARTED;

    u32 after = Xil_In32(addr);  /* May trigger a synchronous data abort. */

    c->protected_value = after;
    c->stage = ST_PROBE_RETURNED;

    xil_printf("A53 protected read returned %08lx; verify XMPU/XPPU violation logs\r\n", (unsigned long)after);


    while (1)
    {
        sleep(2);
    }
}



