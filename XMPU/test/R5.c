
/*
 * ZCU102 R5F0 - DDR XMPU Protection
 * Vitis 2019.2 standalone, RPU split mode.
 *
 * Protects DDR region:
 * 0x70000000 - 0x700FFFFF
 *
 * Configures XMPU1 and XMPU2 using region 15.
 */

#include "xil_io.h"
#include "xil_printf.h"
#include "sleep.h"


#define DDR_XMPU1           0xFD010000U
#define DDR_XMPU2           0xFD020000U

#define PROTECTED_ADDR      0x70000000U

#define XMPU_REGION         15U
#define XMPU_REGION_OFFSET  (0x100U + 16U * XMPU_REGION)

#define XMPU_MASTER         0x00000000U
#define XMPU_CONFIG         0x00000001U

#define REG_CTRL            0x0000U
#define REG_LOCK            0x0020U
#define REG_POISON          0x000CU

#define POISON_ATTRIB       0x00100000U


static int ProtectDDR(void)
{
    const u32 bases[2] = { DDR_XMPU1, DDR_XMPU2 };
    const u32 off = XMPU_REGION_OFFSET;

    /* Encode the DDR address into the XMPU register format. */
    const u32 addr = PROTECTED_ADDR >> 12;

    /* Check both XMPUs before changing their configuration. */
    if ((PROTECTED_ADDR & 0xFFFFFU) != 0U) return 0;

    for (u32 i = 0; i < 2U; i++)
    {
        if (Xil_In32(bases[i] + REG_LOCK) != 0U) return 0;
        if ((Xil_In32(bases[i] + REG_CTRL) & 4U) != 0U) return 0;
        if ((Xil_In32(bases[i] + off + 12U) & 1U) != 0U) return 0;
    }

    /* Configure both DDR XMPU paths. */
    for (u32 i = 0; i < 2U; i++)
    {
        u32 base = bases[i];

        /* Disable the region while programming it. */
        Xil_Out32(base + off + 12U, 0x00000008U);

        /* Protected address range: 0x70000000 - 0x700FFFFF. */
        Xil_Out32(base + off, addr);
        Xil_Out32(base + off + 4U, addr);

        /* Match all master IDs reaching this XMPU. */
        Xil_Out32(base + off + 8U, XMPU_MASTER);

        /* Configure the poison attribute. */
        u32 poison = Xil_In32(base + REG_POISON);
        Xil_Out32(base + REG_POISON, poison | POISON_ATTRIB);

        /* Enable region with read/write permissions denied. */
        Xil_Out32(base + off + 12U, XMPU_CONFIG);

        /* Verify the configuration. */
        if (Xil_In32(base + off) != addr ||
            Xil_In32(base + off + 4U) != addr ||
            Xil_In32(base + off + 8U) != XMPU_MASTER ||
            Xil_In32(base + off + 12U) != XMPU_CONFIG ||
            (Xil_In32(base + REG_POISON) & POISON_ATTRIB) == 0U)
        {
            return 0;
        }
    }

    return 1;
}


int main(void)
{

	xil_printf("\r\n Hello from R5 r\n");
	usleep(5000000);
    xil_printf("\r\nProtecting DDR region 0x70000000 - 0x700FFFFF...\r\n");

    if (ProtectDDR())
    {
        xil_printf("XMPU protection configured successfully.\r\n");
    }
    else
    {
        xil_printf("XMPU protection configuration failed.\r\n");
    }

    while (1) sleep(2);
}
