#ifndef PROTECTION_DEMO_COMMON_H
#define PROTECTION_DEMO_COMMON_H

#include "xil_types.h"

/* Reserve BOTH ranges in all three linker scripts / memory allocations. */
#define DEMO_DDR_ADDR            0x70000000U /* Protected 1 MiB page */
#define SYNC_DDR_ADDR            0x70100000U /* NOT protected; handshake only */
#define DEMO_DDR_MAGIC           0xA5C35A3CU
#define TEST_IPI_WORD            0x13579BDFU

#define DDR_XMPU0               0xFD000000U
#define DDR_XMPU1               0xFD010000U
#define DDR_XMPU2               0xFD020000U
#define XPPU_BASE               0xFF980000U
#define IPI_MSG_RAM_BASE        0xFF990000U

#define REG_CTRL                 0x0000U
#define REG_ERR_STATUS1          0x0004U
#define REG_ERR_STATUS2          0x0008U
#define REG_ISR                  0x0010U
#define REG_IMR                  0x0014U
#define REG_LOCK                 0x0020U

#define EXP_AUDIT                0U
#define EXP_XMPU                1U
#define EXP_XPPU                2U

#define ST_INIT                  0U
#define ST_BASELINE_READY        1U
#define ST_BASELINE_DONE         2U
#define ST_PROTECTED_READY       3U
#define ST_PROBE_STARTED         4U
#define ST_PROBE_RETURNED        5U
#define ST_SKIPPED               6U

/* Shared, unprotected DDR control block. All fields are one 32-bit word. */
typedef struct {
    volatile u32 stage;
    volatile u32 experiment;
    volatile u32 probe_addr;
    volatile u32 baseline_value;
    volatile u32 protected_value;
} DemoControl;

#define DEMO_CTRL ((DemoControl *)(UINTPTR)SYNC_DDR_ADDR)

#endif
