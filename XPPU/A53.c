
#include "xil_io.h"
#include "xil_cache.h"
#include "xil_printf.h"
#include "sleep.h"

#define SYNC_ADDR    0x70100000U

#define INIT         0U
#define BASE_READY   1U
#define BASE_DONE    2U
#define PROT_READY   3U
#define PROBE_START  4U
#define PROBE_DONE   5U
#define SKIPPED      6U

typedef struct {
    volatile u32 stage;
    volatile u32 address;
    volatile u32 before;
    volatile u32 after;
} Control;

#define CTRL ((Control *)(UINTPTR)SYNC_ADDR)

int main(void)
{
    xil_printf("\r\n=== A53 XPPU ACCESS TEST ===\r\n");

    Xil_DCacheDisable();

    Control *c = CTRL;

    xil_printf("Waiting for R5F0...\r\n");

    while (c->stage != BASE_READY && c->stage != SKIPPED)
        usleep(1000);

    if (c->stage == SKIPPED)
    {
        xil_printf("R5F0 skipped experiment\r\n");
        while (1) sleep(2);
    }

    u32 addr = c->address;

    /* Read before XPPU protection. */
    xil_printf("\r\nReading %08lx BEFORE protection\r\n", (unsigned long)addr);

    u32 before = Xil_In32(addr);

    c->before = before;
    c->stage = BASE_DONE;

    xil_printf("A53 baseline read = %08lx\r\n", (unsigned long)before);

    /* Wait for R5F0 to configure XPPU. */
    while (c->stage != PROT_READY && c->stage != SKIPPED)
        usleep(1000);

    if (c->stage == SKIPPED)
    {
        xil_printf("Protection test skipped\r\n");
        while (1) sleep(2);
    }

    /* Attempt the same read after protection. */
    xil_printf("\r\nReading %08lx AFTER protection\r\n", (unsigned long)addr);

    c->stage = PROBE_START;

    u32 after = Xil_In32(addr);

    c->after = after;
    c->stage = PROBE_DONE;

    xil_printf("A53 protected read returned %08lx\r\n", (unsigned long)after);

    while (1) sleep(2);
}
