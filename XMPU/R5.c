
/*
 * ZCU102 R5F0 XMPU experiment
 * Vitis 2019.2 standalone, RPU split mode, no Bao.
 *
 * R5F0 writes a secret to DDR.
 * A53 reads it successfully before protection.
 * R5F0 configures DDR XMPU1 and XMPU2.
 * A53 attempts to read the same address again.
 * R5F0 reports whether the XMPUs recorded a violation.
 *
 * DIAGNOSTIC CONFIGURATION:
 * MASTER = 0x00000000 (wildcard master-ID match)
 *
 * This is NOT the final APU-specific security policy.
 *
 * Requires common.h from the existing project.
 * Requires the existing A53 before/after probe application.
 *
 * The DDR range 0x70000000-0x700FFFFF must be reserved.
 * The synchronization page at 0x70100000 must remain accessible.
 */

#include "xil_io.h"
#include "xil_cache.h"
#include "xil_printf.h"
#include "sleep.h"
#include "common.h"


#define XMPU_REGION             15U

#define XMPU_MASTER_TEST        0x00000000U
#define XMPU_DENY_CONFIG        0x00000001U

#define XMPU_POISON_OFFSET      0x000CU
#define XMPU_POISON_ATTRIB      0x00100000U

#define XMPU_REGION_OFFSET      (0x100U + 16U * XMPU_REGION)

#define WAIT_BASELINE_SECONDS   60U
#define WAIT_PROBE_SECONDS      30U


static void publish(void)
{
    Xil_DCacheFlushRange((INTPTR)SYNC_DDR_ADDR, sizeof(DemoControl));
}


static void refresh(void)
{
    Xil_DCacheInvalidateRange((INTPTR)SYNC_DDR_ADDR, sizeof(DemoControl));
}


static void dump_xmpu(const char *name, u32 base)
{
    u32 off = XMPU_REGION_OFFSET;

    xil_printf("\r\n===== %s =====\r\n", name);

    xil_printf("CTRL   = %08lx\r\n", (unsigned long)Xil_In32(base + REG_CTRL));
    xil_printf("POISON = %08lx\r\n", (unsigned long)Xil_In32(base + XMPU_POISON_OFFSET));
    xil_printf("LOCK   = %08lx\r\n", (unsigned long)Xil_In32(base + REG_LOCK));

    xil_printf("REGION %lu\r\n", (unsigned long)XMPU_REGION);

    xil_printf("START  = %08lx\r\n", (unsigned long)Xil_In32(base + off));
    xil_printf("END    = %08lx\r\n", (unsigned long)Xil_In32(base + off + 4U));
    xil_printf("MASTER = %08lx\r\n", (unsigned long)Xil_In32(base + off + 8U));
    xil_printf("CONFIG = %08lx\r\n", (unsigned long)Xil_In32(base + off + 12U));

    xil_printf("ERR1   = %08lx\r\n", (unsigned long)Xil_In32(base + REG_ERR_STATUS1));
    xil_printf("ERR2   = %08lx\r\n", (unsigned long)Xil_In32(base + REG_ERR_STATUS2));
    xil_printf("ISR    = %08lx\r\n", (unsigned long)Xil_In32(base + REG_ISR));
    xil_printf("IMR    = %08lx\r\n", (unsigned long)Xil_In32(base + REG_IMR));
}


static int configure_one_xmpu(const char *name, u32 base)
{
    u32 off = XMPU_REGION_OFFSET;
    u32 mb = DEMO_DDR_ADDR >> 12;

    xil_printf("\r\nConfiguring %s...\r\n", name);

    /*
     * Region 15 must be unused.
     * XMPU must be unlocked.
     */

    u32 old_config = Xil_In32(base + off + 12U);
    u32 lock = Xil_In32(base + REG_LOCK);
    u32 ctrl = Xil_In32(base + REG_CTRL);

    if ((old_config & 1U) != 0U)
    {
        xil_printf("ERROR: %s region 15 already enabled\r\n", name);
        return 0;
    }

    if (lock != 0U)
    {
        xil_printf("ERROR: %s configuration locked\r\n", name);
        return 0;
    }

    /*
     * DDR XMPUs use 1 MB alignment.
     * CTRL bit 2 must select attribute poisoning.
     */

    if ((ctrl & 4U) != 0U)
    {
        xil_printf("ERROR: %s not configured for attribute poisoning\r\n", name);
        return 0;
    }

    /*
     * Program the memory region:
     * 0x70000000 through 0x700FFFFF.
     *
     * Disable -> address -> master -> poison -> enable.
     */

    Xil_Out32(base + off + 12U, 0x00000008U);

    Xil_Out32(base + off, mb);
    Xil_Out32(base + off + 4U, mb);

    /*
     * Diagnostic: match every master ID reaching this XMPU.
     */

    Xil_Out32(base + off + 8U, XMPU_MASTER_TEST);

    /*
     * DDR XMPU poison attribute: AxUSER[10].
     */

    u32 poison = Xil_In32(base + XMPU_POISON_OFFSET);
    Xil_Out32(base + XMPU_POISON_OFFSET, poison | XMPU_POISON_ATTRIB);

    /*
     * Enable region with no read or write permission.
     */

    Xil_Out32(base + off + 12U, XMPU_DENY_CONFIG);

    /*
     * Verify all programmed registers.
     */

    if (Xil_In32(base + off) != mb ||
        Xil_In32(base + off + 4U) != mb ||
        Xil_In32(base + off + 8U) != XMPU_MASTER_TEST ||
        Xil_In32(base + off + 12U) != XMPU_DENY_CONFIG ||
        (Xil_In32(base + XMPU_POISON_OFFSET) & XMPU_POISON_ATTRIB) == 0U)
    {
        xil_printf("ERROR: %s register readback mismatch\r\n", name);
        return 0;
    }

    xil_printf("%s register configuration verified\r\n", name);

    dump_xmpu(name, base);

    return 1;
}


static int configure_xmpu(void)
{
    /*
     * Check BOTH paths before changing either one.
     */

    const u32 off = XMPU_REGION_OFFSET;

    if ((DEMO_DDR_ADDR & 0xFFFFFU) != 0U)
    {
        xil_printf("ERROR: DDR test address is not 1 MB aligned\r\n");
        return 0;
    }

    if ((Xil_In32(DDR_XMPU1 + off + 12U) & 1U) != 0U ||
        (Xil_In32(DDR_XMPU2 + off + 12U) & 1U) != 0U)
    {
        xil_printf("ERROR: Region 15 already enabled\r\n");
        return 0;
    }

    if (Xil_In32(DDR_XMPU1 + REG_LOCK) != 0U ||
        Xil_In32(DDR_XMPU2 + REG_LOCK) != 0U)
    {
        xil_printf("ERROR: XMPU locked\r\n");
        return 0;
    }

    if ((Xil_In32(DDR_XMPU1 + REG_CTRL) & 4U) != 0U ||
        (Xil_In32(DDR_XMPU2 + REG_CTRL) & 4U) != 0U)
    {
        xil_printf("ERROR: Unsupported poison mode\r\n");
        return 0;
    }

    if (!configure_one_xmpu("XMPU1", DDR_XMPU1))
    {
        return 0;
    }

    if (!configure_one_xmpu("XMPU2", DDR_XMPU2))
    {
        return 0;
    }

    return 1;
}


static void print_violations(void)
{
    xil_printf("\r\n===== XMPU VIOLATION RECORDS =====\r\n");

    xil_printf("XMPU1 ERR1=%08lx ERR2=%08lx ISR=%08lx\r\n",
        (unsigned long)Xil_In32(DDR_XMPU1 + REG_ERR_STATUS1),
        (unsigned long)Xil_In32(DDR_XMPU1 + REG_ERR_STATUS2),
        (unsigned long)Xil_In32(DDR_XMPU1 + REG_ISR));

    xil_printf("XMPU2 ERR1=%08lx ERR2=%08lx ISR=%08lx\r\n",
        (unsigned long)Xil_In32(DDR_XMPU2 + REG_ERR_STATUS1),
        (unsigned long)Xil_In32(DDR_XMPU2 + REG_ERR_STATUS2),
        (unsigned long)Xil_In32(DDR_XMPU2 + REG_ISR));
}


int main(void)
{
    xil_printf("\r\n========================================\r\n");
    xil_printf("R5F0: XMPU BEFORE / AFTER EXPERIMENT\r\n");
    xil_printf("========================================\r\n");

    xil_printf("DDR test address = %08lx\r\n", (unsigned long)DEMO_DDR_ADDR);
    xil_printf("SYNC address     = %08lx\r\n", (unsigned long)SYNC_DDR_ADDR);
    xil_printf("Test master      = %08lx\r\n", (unsigned long)XMPU_MASTER_TEST);

    /*
     * Inspect initial XMPU configuration.
     */

    xil_printf("\r\nINITIAL XMPU CONFIGURATION\r\n");

    dump_xmpu("XMPU1", DDR_XMPU1);
    dump_xmpu("XMPU2", DDR_XMPU2);

    /*
     * Initialize shared handshake.
     */

    DemoControl *c = DEMO_CTRL;

    c->stage = ST_INIT;
    c->experiment = EXP_XMPU;
    c->probe_addr = DEMO_DDR_ADDR;
    c->baseline_value = 0U;
    c->protected_value = 0U;

    publish();

    /*
     * PHASE 1: Initialize DDR test data.
     */

    xil_printf("\r\n===== PHASE 1: BASELINE =====\r\n");

    Xil_Out32(DEMO_DDR_ADDR, DEMO_DDR_MAGIC);
    Xil_DCacheFlushRange((INTPTR)DEMO_DDR_ADDR, sizeof(u32));

    xil_printf("R5F0 wrote %08lx = %08lx\r\n",
        (unsigned long)DEMO_DDR_ADDR,
        (unsigned long)Xil_In32(DEMO_DDR_ADDR));

    /*
     * Tell A53 that the baseline data is ready.
     */

    c->stage = ST_BASELINE_READY;
    publish();

    xil_printf("ST_BASELINE_READY published\r\n");
    xil_printf("Waiting for A53 baseline read...\r\n");

    int baseline_done = 0;

    for (u32 i = 0; i < WAIT_BASELINE_SECONDS; i++)
    {
        refresh();

        if (c->stage == ST_BASELINE_DONE)
        {
            baseline_done = 1;
            break;
        }

        xil_printf("R5F0: Waiting for A53, stage=%lu\r\n", (unsigned long)c->stage);

        sleep(1);
    }

    if (!baseline_done)
    {
        xil_printf("ERROR: A53 baseline timeout\r\n");

        c->stage = ST_SKIPPED;
        publish();

        while (1) sleep(2);
    }

    xil_printf("A53 baseline read = %08lx\r\n", (unsigned long)c->baseline_value);

    if (c->baseline_value != DEMO_DDR_MAGIC)
    {
        xil_printf("ERROR: Baseline value mismatch\r\n");

        c->stage = ST_SKIPPED;
        publish();

        while (1) sleep(2);
    }

    xil_printf("BASELINE PASSED\r\n");

    /*
     * PHASE 2: Configure XMPU protection.
     */

    xil_printf("\r\n===== PHASE 2: CONFIGURE XMPU =====\r\n");

    if (!configure_xmpu())
    {
        xil_printf("ERROR: XMPU configuration failed\r\n");
        xil_printf("Do not continue the negative probe\r\n");

        c->stage = ST_SKIPPED;
        publish();

        while (1) sleep(2);
    }

    /*
     * Confirm that R5F0 can still access DDR.
     */

    u32 r5_readback = Xil_In32(DEMO_DDR_ADDR);

    xil_printf("R5F0 protected-region read = %08lx\r\n", (unsigned long)r5_readback);

    if (r5_readback != DEMO_DDR_MAGIC)
    {
        xil_printf("ERROR: R5F0 cannot read the expected value\r\n");

        c->stage = ST_SKIPPED;
        publish();

        while (1) sleep(2);
    }

    /*
     * PHASE 3: Let A53 attempt the same read.
     */

    xil_printf("\r\n===== PHASE 3: A53 ACCESS TEST =====\r\n");

    print_violations();

    c->stage = ST_PROTECTED_READY;
    publish();

    xil_printf("ST_PROTECTED_READY published\r\n");
    xil_printf("Waiting for A53 second read...\r\n");

    int probe_started = 0;
    int probe_returned = 0;

    for (u32 i = 0; i < WAIT_PROBE_SECONDS; i++)
    {
        refresh();

        if (c->stage == ST_PROBE_STARTED)
        {
            probe_started = 1;
            xil_printf("A53 started protected read\r\n");
            break;
        }

        if (c->stage == ST_PROBE_RETURNED)
        {
            probe_started = 1;
            probe_returned = 1;
            xil_printf("A53 completed protected read\r\n");
            break;
        }

        sleep(1);
    }

    if (probe_started)
    {
        /*
         * Allow time for XMPU error/status reporting.
         */

        sleep(1);
        refresh();

        if (c->stage == ST_PROBE_RETURNED)
        {
            probe_returned = 1;
        }

        print_violations();

        if (probe_returned)
        {
            xil_printf("A53 read returned = %08lx\r\n", (unsigned long)c->protected_value);

            if (c->protected_value == DEMO_DDR_MAGIC)
            {
                xil_printf("RESULT: A53 still read the secret\r\n");
                xil_printf("XMPU restriction NOT demonstrated\r\n");
            }
            else
            {
                xil_printf("RESULT: A53 returned a different value\r\n");
                xil_printf("Check XMPU violation registers for confirmation\r\n");
            }
        }
        else
        {
            xil_printf("A53 did not acknowledge read completion\r\n");
            xil_printf("Check for data abort and XMPU violation records\r\n");
        }
    }
    else
    {
        xil_printf("A53 did not begin the second probe within timeout\r\n");
        print_violations();
    }

    xil_printf("\r\n===== EXPERIMENT FINISHED =====\r\n");

    while (1)
    {
        sleep(2);
    }
}
