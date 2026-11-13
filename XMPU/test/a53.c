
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



	int *a = (int*)0x70000000;
	*a = 1;
	Xil_DCacheFlushRange((INTPTR)a, sizeof(int));
	while(1)
	{
		xil_printf("a = %d\r\n", *a);
		Xil_DCacheInvalidateRange((INTPTR)a, sizeof(int));
		usleep(500000);

	}


}




