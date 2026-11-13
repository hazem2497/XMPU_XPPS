
#include "xil_io.h"
#include "xil_printf.h"
#include "sleep.h"

#define IPI_R5F1     0xFF320000U
#define R5F0_MASK    0x00000100U
#define MSG_ADDR     0xFF990040U

int main(void)
{
    xil_printf("\r\nR5F1 receiver started\r\n");

    while (1)
    {
        if (Xil_In32(IPI_R5F1 + 0x10U) & R5F0_MASK)
        {
            u32 msg = Xil_In32(MSG_ADDR);

            xil_printf("R5F1 received = %08lx\r\n", (unsigned long)msg);

            /* Clear pending IPI from R5F0. */
            Xil_Out32(IPI_R5F1 + 0x10U, R5F0_MASK);
        }

        usleep(1000);
    }
}
