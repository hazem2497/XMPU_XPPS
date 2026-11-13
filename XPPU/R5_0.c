
#include "xil_io.h"
#include "xil_cache.h"
#include "xil_printf.h"
#include "sleep.h"

#define IPI_R5F0       0xFF310000U
#define R5F1_MASK      0x00000200U
#define MSG_ADDR       0xFF990040U
#define MSG_VALUE      0x13579BDFU

#define XPPU_BASE      0xFF980000U
#define APER_REG       0xFF981408U
#define APU_PROFILE    3U
#define APU_PROFILE_ID 0x83C00080U

#define SYNC_ADDR      0x70100000U

#define INIT           0U
#define BASE_READY     1U
#define BASE_DONE      2U
#define PROT_READY     3U
#define PROBE_START    4U
#define PROBE_DONE     5U
#define SKIPPED        6U

typedef struct {
    volatile u32 stage;
    volatile u32 address;
    volatile u32 before;
    volatile u32 after;
} Control;

#define CTRL ((Control *)(UINTPTR)SYNC_ADDR)


static void Publish(void)
{
    Xil_DCacheFlushRange((INTPTR)SYNC_ADDR, sizeof(Control));
}

static void Refresh(void)
{
    Xil_DCacheInvalidateRange((INTPTR)SYNC_ADDR, sizeof(Control));
}

static void Stop(void)
{
    CTRL->stage = SKIPPED;
    Publish();
    while (1) sleep(2);
}

static int SendIPI(void)
{
    /* Wait until no previous request is pending. */
    if (Xil_In32(IPI_R5F0 + 0x04U) & R5F1_MASK)
    {
        xil_printf("Previous IPI still pending\r\n");
        return 0;
    }

    Xil_Out32(MSG_ADDR, MSG_VALUE);
    Xil_Out32(IPI_R5F0 + 0x00U, R5F1_MASK);

    /* Wait for R5F1 to clear its pending interrupt. */
    for (u32 i = 0; i < 5000U; i++)
    {
        if ((Xil_In32(IPI_R5F0 + 0x04U) & R5F1_MASK) == 0U)
            return 1;

        usleep(1000);
    }

    return 0;
}

static u32 Parity(u32 x)
{
    x ^= x >> 16;
    x ^= x >> 8;
    x ^= x >> 4;
    x ^= x >> 2;
    x ^= x >> 1;
    return x & 1U;
}

static u32 WithParity(u32 value)
{
    value &= 0x0FFFFFFFU;

    value |= Parity(value & 0x0000001FU) << 28;
    value |= Parity(value & 0x000003E0U) << 29;
    value |= Parity(value & 0x00007C00U) << 30;
    value |= Parity(value & 0x080F8000U) << 31;

    return value;
}

static int ConfigureXPPU(void)
{
    u32 ctrl = Xil_In32(XPPU_BASE + 0x00U);
    u32 profile = Xil_In32(XPPU_BASE + 0x100U + 4U * APU_PROFILE);
    u32 old = Xil_In32(APER_REG);

    xil_printf("XPPU CTRL before = %08lx\r\n", (unsigned long)ctrl);
    xil_printf("MASTER_ID03 = %08lx\r\n", (unsigned long)profile);
    xil_printf("Aperture 258 before = %08lx\r\n", (unsigned long)old);

    if (profile != APU_PROFILE_ID)
    {
        xil_printf("Unexpected APU master profile\r\n");
        return 0;
    }

    /*
     * The APU must not be allowed by another matching profile.
     * This test expects the reset profile table from our audit.
     */
    if (Xil_In32(XPPU_BASE + 0x110U) != 0x83C30080U)
    {
        xil_printf("Unexpected overlapping profile 4\r\n");
        return 0;
    }

    /*
     * Deny APU profile 3 while preserving other permissions.
     * Profile 4 is also APU-related and must remain denied.
     * Enable non-secure access for other authorized profiles.
     */
    /* Permit only profiles 0, 1, and 2 for aperture 258. */
    u32 value = old & 0x00000007U;

    /* Allow Secure and Non-secure transactions for permitted masters. */
    value |= (1U << 27);

    value = WithParity(value);

    Xil_Out32(APER_REG, value);

    /* Verify the register write. */
    u32 check = Xil_In32(APER_REG);

    xil_printf("Aperture 258 after = %08lx\r\n", (unsigned long)check);

    if (check != value)
    {
        xil_printf("XPPU aperture write failed\r\n");
        return 0;
    }

    /*
     * WARNING: Enables XPPU permission checking globally.
     */
    Xil_Out32(XPPU_BASE + 0x00U, ctrl | 1U);

    ctrl = Xil_In32(XPPU_BASE + 0x00U);

    xil_printf("XPPU CTRL after = %08lx\r\n", (unsigned long)ctrl);

    return (ctrl & 1U) != 0U;
}

static void PrintErrors(void)
{
    xil_printf("XPPU ERR1=%08lx ERR2=%08lx ISR=%08lx\r\n",
        (unsigned long)Xil_In32(XPPU_BASE + 0x04U),
        (unsigned long)Xil_In32(XPPU_BASE + 0x08U),
        (unsigned long)Xil_In32(XPPU_BASE + 0x10U));
}

int main(void)
{
    xil_printf("\r\n=== R5F0 XPPU EXPERIMENT ===\r\n");

    Control *c = CTRL;

    c->stage = INIT;
    c->address = MSG_ADDR;
    c->before = 0U;
    c->after = 0U;
    Publish();

    xil_printf("Message address = %08lx\r\n", (unsigned long)MSG_ADDR);

    /* PHASE 1: Normal communication. */
    xil_printf("\r\nPHASE 1: Sending IPI to R5F1\r\n");

    if (!SendIPI())
    {
        xil_printf("R5F1 acknowledgment failed\r\n");
        Stop();
    }

    xil_printf("R5F1 acknowledged IPI\r\n");

    c->stage = BASE_READY;
    Publish();

    xil_printf("Waiting for A53 baseline read...\r\n");

    int baseline = 0;

    for (u32 i = 0; i < 300U; i++)
    {
        Refresh();

        if (c->stage == BASE_DONE)
        {
            baseline = 1;
            break;
        }

        usleep(100000);
    }

    if (!baseline || c->before != MSG_VALUE)
    {
        xil_printf("A53 baseline failed\r\n");
        Stop();
    }

    xil_printf("A53 baseline = %08lx\r\n", (unsigned long)c->before);

    /* PHASE 2: Enable XPPU and deny A53. */
    xil_printf("\r\nPHASE 2: Protecting IPI buffer\r\n");

    if (!ConfigureXPPU())
    {
        xil_printf("XPPU configuration failed\r\n");
        Stop();
    }

    xil_printf("XPPU configuration registers verified\r\n");

    /* Confirm authorized communication still works. */
    xil_printf("Sending IPI again after protection...\r\n");

    if (!SendIPI())
    {
        xil_printf("R5F1 acknowledgment failed after protection\r\n");
        PrintErrors();
        Stop();
    }

    xil_printf("R5F1 acknowledged after protection\r\n");

    /* PHASE 3: Unauthorized A53 read. */
    xil_printf("\r\nPHASE 3: A53 attempts protected read\r\n");

    PrintErrors();

    c->stage = PROT_READY;
    Publish();

    for (u32 i = 0; i < 100U; i++)
    {
        Refresh();

        if (c->stage == PROBE_START || c->stage == PROBE_DONE)
            break;

        usleep(100000);
    }

    sleep(2);
    Refresh();

    PrintErrors();

    if (c->stage == PROBE_DONE)
    {
        xil_printf("A53 read returned %08lx\r\n", (unsigned long)c->after);

        if (c->after == MSG_VALUE)
            xil_printf("A53 still obtained the message; denial NOT demonstrated\r\n");
    }
    else
    {
        xil_printf("A53 did not complete protected read\r\n");
        xil_printf("Check XPPU error registers and A53 exception\r\n");
    }

    xil_printf("\r\nExperiment finished\r\n");

    while (1) sleep(2);
}
