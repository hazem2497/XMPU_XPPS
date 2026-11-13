/*
 * ZCU102 A53 standalone XMPU experiment.
 *
 * Read protected DDR before and after R5F0 configures XMPU.
 * Catch a synchronous Data Abort and continue execution.
 *
 * AArch64 only.
 */

#include "xil_printf.h"
#include "xil_io.h"
#include "xil_cache.h"
#include "xil_exception.h"
#include "sleep.h"
#include "common.h"


static volatile u32 ProbeActive = 0U;
static volatile u32 ProbeFaulted = 0U;

static volatile u64 FaultESR = 0U;
static volatile u64 FaultFAR = 0U;
static volatile u64 FaultELR = 0U;


/*
 * Synchronous exception handler.
 *
 * Handles only a Data Abort during our controlled
 * one-instruction protected-memory read.
 */

static void SyncExceptionHandler(void *Ref)
{
    (void)Ref;

    u64 current_el;
    u64 esr;
    u64 far;
    u64 elr;

    __asm__ volatile("mrs %0, CurrentEL" : "=r"(current_el));

    u32 level = (u32)((current_el >> 2) & 3U);

    if (level == 3U)
    {
        __asm__ volatile("mrs %0, ESR_EL3" : "=r"(esr));
        __asm__ volatile("mrs %0, FAR_EL3" : "=r"(far));
        __asm__ volatile("mrs %0, ELR_EL3" : "=r"(elr));
    }
    else if (level == 2U)
    {
        __asm__ volatile("mrs %0, ESR_EL2" : "=r"(esr));
        __asm__ volatile("mrs %0, FAR_EL2" : "=r"(far));
        __asm__ volatile("mrs %0, ELR_EL2" : "=r"(elr));
    }
    else
    {
        __asm__ volatile("mrs %0, ESR_EL1" : "=r"(esr));
        __asm__ volatile("mrs %0, FAR_EL1" : "=r"(far));
        __asm__ volatile("mrs %0, ELR_EL1" : "=r"(elr));
    }

    u32 ec = (u32)((esr >> 26) & 0x3FU);

    /*
     * EC = 0x24: Data Abort from a lower EL.
     * EC = 0x25: Data Abort from the current EL.
     */

    if (ProbeActive != 1U || (ec != 0x24U && ec != 0x25U))
    {
        xil_printf("A53: Unexpected synchronous exception!\r\n");
        xil_printf("ESR=%08lx%08lx\r\n", (unsigned long)(esr >> 32), (unsigned long)esr);

        while (1);
    }

    FaultESR = esr;
    FaultFAR = far;
    FaultELR = elr;

    ProbeFaulted = 1U;

    /*
     * Skip the faulting AArch64 LDR instruction.
     * Every AArch64 instruction is 4 bytes.
     */

    elr += 4U;

    if (level == 3U)
    {
        __asm__ volatile("msr ELR_EL3, %0" :: "r"(elr));
    }
    else if (level == 2U)
    {
        __asm__ volatile("msr ELR_EL2, %0" :: "r"(elr));
    }
    else
    {
        __asm__ volatile("msr ELR_EL1, %0" :: "r"(elr));
    }

    __asm__ volatile("isb" ::: "memory");

    /*
     * Returning to the BSP exception wrapper allows
     * execution to resume after the faulting instruction.
     */
}


int main(void)
{
    xil_printf("\r\n=== A53: BEFORE / AFTER ACCESS PROBE ===\r\n");

    Xil_DCacheDisable();

    /*
     * Register our synchronous exception handler.
     */

    Xil_ExceptionInit();

    Xil_ExceptionRegisterHandler(XIL_EXCEPTION_ID_SYNC_INT, SyncExceptionHandler, NULL);

    xil_printf("A53: Synchronous exception handler registered\r\n");

    DemoControl *c = DEMO_CTRL;

    xil_printf("Waiting for R5F0 baseline-ready flag...\r\n");

    while (c->stage != ST_BASELINE_READY)
    {
        xil_printf("A53: Waiting for baseline, flag=%lu\r\n", (unsigned long)c->stage);
        sleep(1);
    }


    /* PHASE 1: Read before protection */

    u32 addr = c->probe_addr;

    xil_printf("PHASE 1: reading %08lx BEFORE protection\r\n", (unsigned long)addr);

    u32 before = Xil_In32(addr);

    c->baseline_value = before;
    c->stage = ST_BASELINE_DONE;

    xil_printf("A53 baseline read = %08lx\r\n", (unsigned long)before);


    /* Wait for R5F0 protection */

    while (c->stage != ST_PROTECTED_READY && c->stage != ST_SKIPPED)
    {
        xil_printf("A53: Waiting for protection, flag=%lu\r\n", (unsigned long)c->stage);
        sleep(1);
    }

    if (c->stage == ST_SKIPPED)
    {
        xil_printf("A53: R5F0 skipped protection\r\n");

        while (1) sleep(2);
    }


    /* PHASE 2: Attempt protected read */

    xil_printf("\r\nPHASE 2: reading SAME address %08lx AFTER protection\r\n", (unsigned long)addr);

    ProbeFaulted = 0U;
    ProbeActive = 1U;

    c->stage = ST_PROBE_STARTED;

    /*
     * Use ONE explicit AArch64 LDR instruction.
     *
     * This is important because the exception handler
     * skips exactly 4 bytes on a Data Abort.
     */

    u32 after = 0U;

    __asm__ volatile("ldr %w0, [%1]" : "=r"(after) : "r"((UINTPTR)addr) : "memory");

    ProbeActive = 0U;


    if (ProbeFaulted)
    {
        xil_printf("\r\nA53: DATA ABORT CAUGHT!\r\n");

        xil_printf("A53: ESR = %08lx%08lx\r\n", (unsigned long)(FaultESR >> 32), (unsigned long)FaultESR);
        xil_printf("A53: FAR = %08lx%08lx\r\n", (unsigned long)(FaultFAR >> 32), (unsigned long)FaultFAR);
        xil_printf("A53: ELR = %08lx%08lx\r\n", (unsigned long)(FaultELR >> 32), (unsigned long)FaultELR);

        xil_printf("A53: Protected read was denied\r\n");
        xil_printf("A53: Continuing execution after exception!\r\n");

        c->protected_value = 0U;
    }
    else
    {
        c->protected_value = after;

        xil_printf("A53: Protected read returned %08lx\r\n", (unsigned long)after);
    }

    c->stage = ST_PROBE_RETURNED;

    xil_printf("\r\nA53: Application is still running!\r\n");

    while (1)
    {
        xil_printf("A53: Alive\r\n");
        sleep(2);
    }
}
