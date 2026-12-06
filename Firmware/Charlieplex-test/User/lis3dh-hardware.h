/*
 * Thx claude for fixing the nack error 
 * LIS3DH driver for the CH32V003 using WCH's hardware I2C1 peripheral.
 *
 * Wiring (default I2C1 pin mapping, no remap):
 *   PC1 = SDA, PC2 = SCL, PC6 = INT1 (optional)
 *   - SDA/SCL need pull-ups (the Adafruit breakout has them on board; many
 *     cheap modules do too, bare chips do not).
 *   - Bare/clone modules: CS must be tied to VDD to select I2C mode.
 *   - SDO/SA0 low  -> address 0x18, SDO/SA0 high -> address 0x19.
 *     By default this driver tries LIS3DH_I2C_ADDR first and then the other
 *     address (see LIS3DH_I2C_AUTODETECT), and remembers the one that answers.
 *
 * Requirements:
 *   - Call SystemCoreClockUpdate() and Delay_Init() before LIS3DH_Init().
 *   - Include this header from exactly one .c file (normally main.c).
 *
 * Diagnostics:
 *   LIS3DH_Init() fills *visualError on failure (see set_vis_err_from_error),
 *   and LIS3DH_GetLastStage() tells you which phase of the transaction failed.
 */

#ifndef LIS3DH_HARDWARE_H
#define LIS3DH_HARDWARE_H

#include <stdint.h>
#include "debug.h"
#include "ch32v00x_i2c.h"
#include "ch32v00x_gpio.h"
#include "ch32v00x_rcc.h"

/* --------------------------- User configuration ------------------------- */

#ifndef LIS3DH_I2C_ADDR
#define LIS3DH_I2C_ADDR             0x18U   /* 7-bit address, SA0 low */
#endif

/* 1: if LIS3DH_I2C_ADDR doesn't answer, also try the other address (0x18/0x19). */
#ifndef LIS3DH_I2C_AUTODETECT
#define LIS3DH_I2C_AUTODETECT       1
#endif

#ifndef LIS3DH_I2C_SPEED
#define LIS3DH_I2C_SPEED            100000UL
#endif

/* Poll-count timeout, not milliseconds. Increase if using a very slow clock. */
#ifndef LIS3DH_I2C_TIMEOUT
#define LIS3DH_I2C_TIMEOUT          100000UL
#endif

/* The LIS3DH needs ~5 ms after power-up before it answers on I2C. */
#ifndef LIS3DH_POWERUP_DELAY_MS
#define LIS3DH_POWERUP_DELAY_MS     20U
#endif

/* How many times LIS3DH_Init() tries to find the device (5 ms apart). */
#ifndef LIS3DH_INIT_RETRIES
#define LIS3DH_INIT_RETRIES         5U
#endif

/* 1: read OUT_X..OUT_Z in one burst (auto-increment). 0: one byte per transaction. */
#ifndef LIS3DH_USE_BURST_READ
#define LIS3DH_USE_BURST_READ       1
#endif

/* Interrupt connection */
#ifndef LIS3DH_INT1_PIN
#define LIS3DH_INT1_PIN             GPIO_Pin_6  /* PC6 */
#endif

/* ----------------------------- LIS3DH registers ------------------------- */

#define LIS3DH_REG_WHO_AM_I         0x0FU
#define LIS3DH_REG_CTRL1            0x20U
#define LIS3DH_REG_CTRL2            0x21U
#define LIS3DH_REG_CTRL3            0x22U
#define LIS3DH_REG_CTRL4            0x23U
#define LIS3DH_REG_CTRL5            0x24U
#define LIS3DH_REG_STATUS           0x27U
#define LIS3DH_REG_OUT_X_L          0x28U
#define LIS3DH_REG_OUT_X_H          0x29U
#define LIS3DH_REG_OUT_Y_L          0x2AU
#define LIS3DH_REG_OUT_Y_H          0x2BU
#define LIS3DH_REG_OUT_Z_L          0x2CU
#define LIS3DH_REG_OUT_Z_H          0x2DU

#define LIS3DH_REG_CLICK_CFG        0x38U
#define LIS3DH_REG_CLICK_SRC        0x39U
#define LIS3DH_REG_CLICK_THS        0x3AU
#define LIS3DH_REG_TIME_LIMIT       0x3BU
#define LIS3DH_REG_TIME_LATENCY     0x3CU
#define LIS3DH_REG_TIME_WINDOW      0x3DU

#define LIS3DH_WHO_AM_I_VALUE       0x33U

/* Setting bit 7 of the sub-address makes the register address auto-increment. */
#define LIS3DH_SUB_AUTO_INCREMENT   0x80U

/* =========================================================
   CLICK EVENT DEFINITIONS
   ========================================================= */

#define LIS3DH_CLICK_ACTIVE     0x40
#define LIS3DH_CLICK_DOUBLE     0x20
#define LIS3DH_CLICK_SINGLE     0x10

#define LIS3DH_CLICK_X          0x01
#define LIS3DH_CLICK_Y          0x02
#define LIS3DH_CLICK_Z          0x04

typedef enum {
    LIS3DH_TAP_OFF = 0,
    LIS3DH_TAP_SINGLE,
    LIS3DH_TAP_DOUBLE,
    LIS3DH_TAP_BOTH
} LIS3DH_TapMode;

/* ----------------------------- Error reporting -------------------------- */

typedef enum
{
    LIS3DH_I2C_ERROR_NONE = 0,
    LIS3DH_I2C_ERROR_INVALID_ARGUMENT,
    LIS3DH_I2C_ERROR_BUS_BUSY_TIMEOUT,
    LIS3DH_I2C_ERROR_START_TIMEOUT,
    LIS3DH_I2C_ERROR_NACK,
    LIS3DH_I2C_ERROR_TRANSMIT_TIMEOUT,
    LIS3DH_I2C_ERROR_RECEIVE_TIMEOUT,
    LIS3DH_I2C_ERROR_WRONG_DEVICE_ID,
    LIS3DH_I2C_ERROR_BUS_ERROR          /* BERR / ARLO flagged by the peripheral */
} LIS3DH_I2C_Error_t;

/* Which phase of the transaction was running when it failed. */
typedef enum
{
    LIS3DH_STAGE_NONE = 0,
    LIS3DH_STAGE_ADDR_W,    /* START + SAD+W        (NACK here = nobody answers at that address) */
    LIS3DH_STAGE_REG,       /* register sub-address byte                                          */
    LIS3DH_STAGE_DATA_TX,   /* data byte written to the device                                    */
    LIS3DH_STAGE_ADDR_R,    /* repeated START + SAD+R                                             */
    LIS3DH_STAGE_DATA_RX    /* reading data back                                                  */
} LIS3DH_I2C_Stage_t;

/* Static because this is a header-only driver. */
static volatile LIS3DH_I2C_Error_t LIS3DH_I2C_LastError = LIS3DH_I2C_ERROR_NONE;
static volatile LIS3DH_I2C_Stage_t LIS3DH_I2C_LastStage = LIS3DH_STAGE_NONE;
static uint8_t  LIS3DH_I2C_Addr = (uint8_t)LIS3DH_I2C_ADDR;
static uint8_t *LIS3DH_visualError = 0;

static LIS3DH_I2C_Error_t LIS3DH_GetLastError(void) { return LIS3DH_I2C_LastError; }
static LIS3DH_I2C_Stage_t LIS3DH_GetLastStage(void) { return LIS3DH_I2C_LastStage; }
static uint8_t            LIS3DH_GetAddress(void)   { return LIS3DH_I2C_Addr; }

/*
 * 1 = invalid argument, 2 = bus stuck busy, 3 = START timeout, 4 = NACK,
 * 5 = transmit timeout, 6 = receive timeout, 7 = wrong WHO_AM_I,
 * 8 = bus error / arbitration lost, 9 = other.
 */
static void set_vis_err_from_error(void)
{
    uint8_t code;

    if (LIS3DH_visualError == 0)
        return;

    switch (LIS3DH_GetLastError())
    {
        case LIS3DH_I2C_ERROR_INVALID_ARGUMENT:  code = 1; break;
        case LIS3DH_I2C_ERROR_BUS_BUSY_TIMEOUT:  code = 2; break;
        case LIS3DH_I2C_ERROR_START_TIMEOUT:     code = 3; break;
        case LIS3DH_I2C_ERROR_NACK:              code = 4; break;
        case LIS3DH_I2C_ERROR_TRANSMIT_TIMEOUT:  code = 5; break;
        case LIS3DH_I2C_ERROR_RECEIVE_TIMEOUT:   code = 6; break;
        case LIS3DH_I2C_ERROR_WRONG_DEVICE_ID:   code = 7; break;
        case LIS3DH_I2C_ERROR_BUS_ERROR:         code = 8; break;
        default:                                 code = 9; break;
    }

    *LIS3DH_visualError = code;
}

/* ----------------------------- Internal helpers ------------------------- */

static void LIS3DH_I2C_ClearErrors(void)
{
    I2C_ClearFlag(I2C1, I2C_FLAG_AF);
    I2C_ClearFlag(I2C1, I2C_FLAG_BERR);
    I2C_ClearFlag(I2C1, I2C_FLAG_ARLO);
    I2C_ClearFlag(I2C1, I2C_FLAG_OVR);
}

/* Returns the error currently flagged by the peripheral, or NONE. */
static LIS3DH_I2C_Error_t LIS3DH_I2C_PendingError(void)
{
    if (I2C_GetFlagStatus(I2C1, I2C_FLAG_AF) != RESET)
        return LIS3DH_I2C_ERROR_NACK;

    if ((I2C_GetFlagStatus(I2C1, I2C_FLAG_BERR) != RESET) ||
        (I2C_GetFlagStatus(I2C1, I2C_FLAG_ARLO) != RESET))
        return LIS3DH_I2C_ERROR_BUS_ERROR;

    return LIS3DH_I2C_ERROR_NONE;
}

/* Wait (without touching LastError) until the peripheral reports the bus idle. */
static void LIS3DH_I2C_WaitIdleQuiet(void)
{
    uint32_t timeout = LIS3DH_I2C_TIMEOUT;

    while ((I2C_GetFlagStatus(I2C1, I2C_FLAG_BUSY) != RESET) && (timeout != 0U))
    {
        timeout--;
    }
}

/* Error path: release the bus and put the peripheral back in a known state. */
static void LIS3DH_I2C_Abort(void)
{
    if (I2C_GetFlagStatus(I2C1, I2C_FLAG_MSL) != RESET)
    {
        I2C_GenerateSTOP(I2C1, ENABLE);
    }

    LIS3DH_I2C_ClearErrors();
    I2C_AcknowledgeConfig(I2C1, ENABLE);
    LIS3DH_I2C_WaitIdleQuiet();
}

/*
 * Clearing ADDR requires reading STAR1 and then STAR2. For receive sequences
 * the ACK/STOP bits must be programmed *before* this call (one-byte case),
 * which is why this isn't hidden inside I2C_CheckEvent().
 */
static void LIS3DH_I2C_ClearADDR(void)
{
    volatile uint16_t tmp;

    tmp = I2C1->STAR1;
    tmp = I2C1->STAR2;
    (void)tmp;
}

static uint8_t LIS3DH_I2C_WaitBusIdle(void)
{
    uint32_t timeout = LIS3DH_I2C_TIMEOUT;

    while (I2C_GetFlagStatus(I2C1, I2C_FLAG_BUSY) != RESET)
    {
        if (timeout-- == 0U)
        {
            LIS3DH_I2C_LastError = LIS3DH_I2C_ERROR_BUS_BUSY_TIMEOUT;
            return 0U;
        }
    }

    return 1U;
}

static uint8_t LIS3DH_I2C_WaitEvent(uint32_t event,
                                    LIS3DH_I2C_Error_t timeout_error)
{
    uint32_t timeout = LIS3DH_I2C_TIMEOUT;
    LIS3DH_I2C_Error_t err;

    while (I2C_CheckEvent(I2C1, event) != READY)
    {
        err = LIS3DH_I2C_PendingError();
        if (err != LIS3DH_I2C_ERROR_NONE)
        {
            LIS3DH_I2C_LastError = err;
            return 0U;
        }

        if (timeout-- == 0U)
        {
            LIS3DH_I2C_LastError = timeout_error;
            return 0U;
        }
    }

    return 1U;
}

static uint8_t LIS3DH_I2C_WaitFlag(uint32_t flag,
                                   LIS3DH_I2C_Error_t timeout_error)
{
    uint32_t timeout = LIS3DH_I2C_TIMEOUT;
    LIS3DH_I2C_Error_t err;

    while (I2C_GetFlagStatus(I2C1, flag) == RESET)
    {
        err = LIS3DH_I2C_PendingError();
        if (err != LIS3DH_I2C_ERROR_NONE)
        {
            LIS3DH_I2C_LastError = err;
            return 0U;
        }

        if (timeout-- == 0U)
        {
            LIS3DH_I2C_LastError = timeout_error;
            return 0U;
        }
    }

    return 1U;
}

/*
 * START (or repeated START) + 7-bit address + direction.
 * Returns with the ADDR flag SET but not yet cleared; the caller clears it
 * with LIS3DH_I2C_ClearADDR() at the right moment.
 * A NACK from the device shows up here as LIS3DH_I2C_ERROR_NACK.
 */
static uint8_t LIS3DH_I2C_StartAddress(uint8_t addr7, uint8_t direction)
{
    I2C_GenerateSTART(I2C1, ENABLE);

    if (!LIS3DH_I2C_WaitEvent(I2C_EVENT_MASTER_MODE_SELECT,
                              LIS3DH_I2C_ERROR_START_TIMEOUT))
        return 0U;

    /* WCH's I2C_Send7bitAddress expects the 7-bit address shifted left once. */
    I2C_Send7bitAddress(I2C1, (uint8_t)(addr7 << 1), direction);

    return LIS3DH_I2C_WaitFlag(I2C_FLAG_ADDR, LIS3DH_I2C_ERROR_TRANSMIT_TIMEOUT);
}

/* ----------------------------- Hardware setup --------------------------- */

/*
 * Free a bus that a slave is holding low. This happens easily during
 * development: resetting/reflashing the MCU in the middle of a transaction
 * leaves the LIS3DH waiting mid-byte with SDA pulled low, and it then NACKs or
 * the peripheral reports BUSY forever until the master clocks it out.
 * Runs with the pins as plain open-drain GPIO, before the I2C peripheral is set up.
 */
static void LIS3DH_I2C_BusRecover(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    uint8_t i;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC | RCC_APB2Periph_AFIO, ENABLE);

    GPIO_SetBits(GPIOC, GPIO_Pin_1 | GPIO_Pin_2);   /* release both lines */
    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_1 | GPIO_Pin_2;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_OD;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_10MHz;
    GPIO_Init(GPIOC, &GPIO_InitStructure);
    Delay_Us(10);

    /* Up to 9 clocks, stop as soon as the slave releases SDA. */
    for (i = 0U; i < 9U; i++)
    {
        if (GPIO_ReadInputDataBit(GPIOC, GPIO_Pin_1) != Bit_RESET)
            break;

        GPIO_ResetBits(GPIOC, GPIO_Pin_2);
        Delay_Us(5);
        GPIO_SetBits(GPIOC, GPIO_Pin_2);
        Delay_Us(5);
    }

    /* Finish with a STOP condition (SDA low -> high while SCL high). */
    GPIO_ResetBits(GPIOC, GPIO_Pin_1);
    Delay_Us(5);
    GPIO_SetBits(GPIOC, GPIO_Pin_2);
    Delay_Us(5);
    GPIO_SetBits(GPIOC, GPIO_Pin_1);
    Delay_Us(5);
}

static void LIS3DH_I2C_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    I2C_InitTypeDef I2C_InitStructure = {0};

    LIS3DH_I2C_BusRecover();

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC | RCC_APB2Periph_AFIO, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_I2C1, ENABLE);

    I2C_DeInit(I2C1);

    /* PC1 = SDA, PC2 = SCL */
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_2 | GPIO_Pin_1;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_OD;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_30MHz;
    GPIO_Init(GPIOC, &GPIO_InitStructure);

    I2C_InitStructure.I2C_ClockSpeed = LIS3DH_I2C_SPEED;
    I2C_InitStructure.I2C_Mode = I2C_Mode_I2C;
    I2C_InitStructure.I2C_DutyCycle = I2C_DutyCycle_2;
    I2C_InitStructure.I2C_OwnAddress1 = 0x00U;
    I2C_InitStructure.I2C_Ack = I2C_Ack_Enable;
    I2C_InitStructure.I2C_AcknowledgedAddress = I2C_AcknowledgedAddress_7bit;

    I2C_Init(I2C1, &I2C_InitStructure);
    I2C_Cmd(I2C1, ENABLE);
    I2C_AcknowledgeConfig(I2C1, ENABLE);

    LIS3DH_I2C_LastError = LIS3DH_I2C_ERROR_NONE;
    LIS3DH_I2C_LastStage = LIS3DH_STAGE_NONE;
}

static void LIS3DH_Int_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC, ENABLE);

    /* INT1 is push-pull active-high by default; pull-down keeps it defined. */
    GPIO_InitStructure.GPIO_Pin = LIS3DH_INT1_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPD;
    GPIO_Init(GPIOC, &GPIO_InitStructure);
}

/* ----------------------------- Register access -------------------------- */

/* Address-only transaction: does anything ACK at addr7? */
static uint8_t LIS3DH_I2C_Probe(uint8_t addr7)
{
    LIS3DH_I2C_LastError = LIS3DH_I2C_ERROR_NONE;
    LIS3DH_I2C_LastStage = LIS3DH_STAGE_ADDR_W;

    if (!LIS3DH_I2C_WaitBusIdle())
        return 0U;

    I2C_AcknowledgeConfig(I2C1, ENABLE);

    if (!LIS3DH_I2C_StartAddress(addr7, I2C_Direction_Transmitter))
    {
        LIS3DH_I2C_Abort();
        return 0U;
    }

    LIS3DH_I2C_ClearADDR();
    I2C_GenerateSTOP(I2C1, ENABLE);
    LIS3DH_I2C_WaitIdleQuiet();
    return 1U;
}

static uint8_t LIS3DH_WriteReg(uint8_t reg, uint8_t value)
{
    LIS3DH_I2C_LastError = LIS3DH_I2C_ERROR_NONE;

    if (!LIS3DH_I2C_WaitBusIdle())
        return 0U;

    I2C_AcknowledgeConfig(I2C1, ENABLE);

    LIS3DH_I2C_LastStage = LIS3DH_STAGE_ADDR_W;
    if (!LIS3DH_I2C_StartAddress(LIS3DH_I2C_Addr, I2C_Direction_Transmitter))
    {
        LIS3DH_I2C_Abort();
        return 0U;
    }
    LIS3DH_I2C_ClearADDR();

    LIS3DH_I2C_LastStage = LIS3DH_STAGE_REG;
    if (!LIS3DH_I2C_WaitFlag(I2C_FLAG_TXE, LIS3DH_I2C_ERROR_TRANSMIT_TIMEOUT))
    {
        LIS3DH_I2C_Abort();
        return 0U;
    }
    I2C_SendData(I2C1, reg);

    LIS3DH_I2C_LastStage = LIS3DH_STAGE_DATA_TX;
    if (!LIS3DH_I2C_WaitFlag(I2C_FLAG_TXE, LIS3DH_I2C_ERROR_TRANSMIT_TIMEOUT))
    {
        LIS3DH_I2C_Abort();
        return 0U;
    }
    I2C_SendData(I2C1, value);

    if (!LIS3DH_I2C_WaitFlag(I2C_FLAG_BTF, LIS3DH_I2C_ERROR_TRANSMIT_TIMEOUT))
    {
        LIS3DH_I2C_Abort();
        return 0U;
    }

    I2C_GenerateSTOP(I2C1, ENABLE);
    LIS3DH_I2C_WaitIdleQuiet();
    return 1U;
}

/*
 * Read n bytes starting at reg. Only n == 1 and n >= 3 are handled here
 * (those have simple, well-defined end-of-receive sequences on this
 * peripheral); LIS3DH_ReadRegs() routes n == 2 around it.
 *
 *   n == 1 : ACK off, clear ADDR, STOP, read              (EV6_3)
 *   n >= 3 : read until 3 bytes remain, then
 *            wait BTF, ACK off, read N-2, wait BTF, STOP, read N-1, read N
 */
static uint8_t LIS3DH_I2C_ReadBlock(uint8_t reg, uint8_t *buf, uint8_t n)
{
    uint8_t i = 0U;
    uint8_t remaining;
    uint8_t sub = (n > 1U) ? (uint8_t)(reg | LIS3DH_SUB_AUTO_INCREMENT) : reg;

    LIS3DH_I2C_LastError = LIS3DH_I2C_ERROR_NONE;

    if (!LIS3DH_I2C_WaitBusIdle())
        return 0U;

    I2C_AcknowledgeConfig(I2C1, ENABLE);

    /* SAD+W, SUB */
    LIS3DH_I2C_LastStage = LIS3DH_STAGE_ADDR_W;
    if (!LIS3DH_I2C_StartAddress(LIS3DH_I2C_Addr, I2C_Direction_Transmitter))
    {
        LIS3DH_I2C_Abort();
        return 0U;
    }
    LIS3DH_I2C_ClearADDR();

    LIS3DH_I2C_LastStage = LIS3DH_STAGE_REG;
    if (!LIS3DH_I2C_WaitFlag(I2C_FLAG_TXE, LIS3DH_I2C_ERROR_TRANSMIT_TIMEOUT))
    {
        LIS3DH_I2C_Abort();
        return 0U;
    }
    I2C_SendData(I2C1, sub);

    if (!LIS3DH_I2C_WaitFlag(I2C_FLAG_BTF, LIS3DH_I2C_ERROR_TRANSMIT_TIMEOUT))
    {
        LIS3DH_I2C_Abort();
        return 0U;
    }

    /* Repeated START, SAD+R */
    LIS3DH_I2C_LastStage = LIS3DH_STAGE_ADDR_R;
    if (!LIS3DH_I2C_StartAddress(LIS3DH_I2C_Addr, I2C_Direction_Receiver))
    {
        LIS3DH_I2C_Abort();
        return 0U;
    }

    LIS3DH_I2C_LastStage = LIS3DH_STAGE_DATA_RX;

    if (n == 1U)
    {
        I2C_AcknowledgeConfig(I2C1, DISABLE);   /* NACK the only byte...      */
        LIS3DH_I2C_ClearADDR();                 /* ...before the clock starts */
        I2C_GenerateSTOP(I2C1, ENABLE);

        if (!LIS3DH_I2C_WaitFlag(I2C_FLAG_RXNE, LIS3DH_I2C_ERROR_RECEIVE_TIMEOUT))
        {
            LIS3DH_I2C_Abort();
            return 0U;
        }
        buf[0] = I2C_ReceiveData(I2C1);
    }
    else
    {
        LIS3DH_I2C_ClearADDR();
        remaining = n;

        while (remaining > 3U)
        {
            if (!LIS3DH_I2C_WaitFlag(I2C_FLAG_RXNE, LIS3DH_I2C_ERROR_RECEIVE_TIMEOUT))
            {
                LIS3DH_I2C_Abort();
                return 0U;
            }
            buf[i++] = I2C_ReceiveData(I2C1);
            remaining--;
        }

        /* Three bytes left: N-2 in DATAR, N-1 in the shift register. */
        if (!LIS3DH_I2C_WaitFlag(I2C_FLAG_BTF, LIS3DH_I2C_ERROR_RECEIVE_TIMEOUT))
        {
            LIS3DH_I2C_Abort();
            return 0U;
        }
        I2C_AcknowledgeConfig(I2C1, DISABLE);
        buf[i++] = I2C_ReceiveData(I2C1);       /* N-2 */

        if (!LIS3DH_I2C_WaitFlag(I2C_FLAG_BTF, LIS3DH_I2C_ERROR_RECEIVE_TIMEOUT))
        {
            LIS3DH_I2C_Abort();
            return 0U;
        }
        I2C_GenerateSTOP(I2C1, ENABLE);
        buf[i++] = I2C_ReceiveData(I2C1);       /* N-1 */

        if (!LIS3DH_I2C_WaitFlag(I2C_FLAG_RXNE, LIS3DH_I2C_ERROR_RECEIVE_TIMEOUT))
        {
            LIS3DH_I2C_Abort();
            return 0U;
        }
        buf[i++] = I2C_ReceiveData(I2C1);       /* N   */
    }

    LIS3DH_I2C_WaitIdleQuiet();
    I2C_AcknowledgeConfig(I2C1, ENABLE);
    return 1U;
}

static uint8_t LIS3DH_ReadReg(uint8_t reg, uint8_t *value)
{
    if (value == 0)
    {
        LIS3DH_I2C_LastError = LIS3DH_I2C_ERROR_INVALID_ARGUMENT;
        return 0U;
    }

    return LIS3DH_I2C_ReadBlock(reg, value, 1U);
}

/* Read consecutive registers. */
static uint8_t LIS3DH_ReadRegs(uint8_t first_reg, uint8_t *buffer, uint8_t count)
{
    uint8_t i;

    if ((buffer == 0) || (count == 0U))
    {
        LIS3DH_I2C_LastError = LIS3DH_I2C_ERROR_INVALID_ARGUMENT;
        return 0U;
    }

#if LIS3DH_USE_BURST_READ
    if (count >= 3U)
        return LIS3DH_I2C_ReadBlock(first_reg, buffer, count);
#endif

    for (i = 0U; i < count; i++)
    {
        if (!LIS3DH_ReadReg((uint8_t)(first_reg + i), &buffer[i]))
            return 0U;
    }

    return 1U;
}

/* ----------------------------- Sensor functions ------------------------- */

/* Look for the device at the configured address (and the alternate one). */
static uint8_t LIS3DH_FindDevice(void)
{
    uint8_t attempt;

    for (attempt = 0U; attempt < LIS3DH_INIT_RETRIES; attempt++)
    {
        if (LIS3DH_I2C_Probe(LIS3DH_I2C_Addr))
            return 1U;

#if LIS3DH_I2C_AUTODETECT
        {
            uint8_t other = (LIS3DH_I2C_Addr == 0x18U) ? 0x19U : 0x18U;

            if (LIS3DH_I2C_Probe(other))
            {
                LIS3DH_I2C_Addr = other;
                return 1U;
            }
        }
#endif

        /* A stuck BUSY flag won't fix itself: rebuild the bus/peripheral. */
        if (LIS3DH_I2C_LastError == LIS3DH_I2C_ERROR_BUS_BUSY_TIMEOUT)
            LIS3DH_I2C_Init();

        Delay_Ms(5);
    }

    return 0U;
}

#define LIS3DH_TRY(expr)                    \
    do {                                    \
        if (!(expr)) {                      \
            set_vis_err_from_error();       \
            return 0U;                      \
        }                                   \
    } while (0)

/*
 * Initialize I2C1 and the LIS3DH.
 * Configuration: 100 Hz, XYZ enabled, high-resolution mode, +/-2 g range,
 * block-data-update enabled. In high-resolution +/-2 g mode, the returned
 * acceleration values below are approximately 1 mg per count.
 *
 * visualErrorPassed (may be NULL) receives a small error code on failure.
 */
static uint8_t LIS3DH_Init(uint8_t *visualErrorPassed)
{
    uint8_t who_am_i = 0U;

    LIS3DH_visualError = visualErrorPassed;
    if (LIS3DH_visualError != 0)
        *LIS3DH_visualError = 0U;

    Delay_Ms(LIS3DH_POWERUP_DELAY_MS);

    LIS3DH_Int_Init();
    LIS3DH_I2C_Init();

    LIS3DH_TRY(LIS3DH_FindDevice());
    LIS3DH_TRY(LIS3DH_ReadReg(LIS3DH_REG_WHO_AM_I, &who_am_i));

    if (who_am_i != LIS3DH_WHO_AM_I_VALUE)
    {
        LIS3DH_I2C_LastError = LIS3DH_I2C_ERROR_WRONG_DEVICE_ID;
        set_vis_err_from_error();
        return 0U;
    }

    LIS3DH_TRY(LIS3DH_WriteReg(LIS3DH_REG_CTRL1, 0x57U));  /* 100 Hz, XYZ on   */
    LIS3DH_TRY(LIS3DH_WriteReg(LIS3DH_REG_CTRL2, 0x00U));
    LIS3DH_TRY(LIS3DH_WriteReg(LIS3DH_REG_CTRL3, 0x00U));
    LIS3DH_TRY(LIS3DH_WriteReg(LIS3DH_REG_CTRL4, 0x88U));  /* BDU, +/-2 g, HR  */
    LIS3DH_TRY(LIS3DH_WriteReg(LIS3DH_REG_CTRL5, 0x00U));

    return 1U;
}

/* Return X/Y/Z acceleration in approximately milli-g (mg). */
static uint8_t LIS3DH_ReadAcceleration(int16_t *x_mg,
                                       int16_t *y_mg,
                                       int16_t *z_mg)
{
    uint8_t raw[6];
    int16_t x_raw, y_raw, z_raw;

    if ((x_mg == 0) || (y_mg == 0) || (z_mg == 0))
    {
        LIS3DH_I2C_LastError = LIS3DH_I2C_ERROR_INVALID_ARGUMENT;
        return 0U;
    }

    if (!LIS3DH_ReadRegs(LIS3DH_REG_OUT_X_L, raw, 6U))
        return 0U;

    x_raw = (int16_t)(((uint16_t)raw[1] << 8) | raw[0]);
    y_raw = (int16_t)(((uint16_t)raw[3] << 8) | raw[2]);
    z_raw = (int16_t)(((uint16_t)raw[5] << 8) | raw[4]);

    /* 12-bit left-justified output in high-resolution mode. */
    *x_mg = (int16_t)(x_raw / 16);
    *y_mg = (int16_t)(y_raw / 16);
    *z_mg = (int16_t)(z_raw / 16);

    return 1U;
}

/* =========================================================
   BUILT-IN TAP DETECTION
   ========================================================= */

// Configure single/double-click detection.
//
// threshold: hardware threshold, 0-127. Depends on the range; for +/-2 g
//            try 40-80 (lower = more sensitive).
// time_limit: maximum click duration.
// latency: minimum delay between clicks.
// window: double-click detection window.
//
// Timing values are in sensor sample periods.

static uint8_t LIS3DH_ConfigureTap(
    LIS3DH_TapMode mode,
    uint8_t threshold,
    uint8_t time_limit,
    uint8_t latency,
    uint8_t window
)
{
    uint8_t click_cfg = 0;
    uint8_t dummy;

    switch (mode)
    {
        case LIS3DH_TAP_SINGLE:
            click_cfg = 0x15;
            break;

        case LIS3DH_TAP_DOUBLE:
            click_cfg = 0x2A;
            break;

        case LIS3DH_TAP_BOTH:
            click_cfg = 0x3F;
            break;

        case LIS3DH_TAP_OFF:
        default:
            click_cfg = 0x00;
            break;
    }

    // Temporarily disable INT1 routing.
    if (!LIS3DH_WriteReg(LIS3DH_REG_CTRL3, 0x00))
        return 0;

    // Enable the selected axes and click types.
    if (!LIS3DH_WriteReg(LIS3DH_REG_CLICK_CFG, click_cfg))
        return 0;

    // Bit 7 = latch click interrupt until CLICK_SRC
    // is read. Bits 6:0 = sensitivity threshold.
    if (!LIS3DH_WriteReg(LIS3DH_REG_CLICK_THS, 0x80 | (threshold & 0x7F)))
        return 0;

    if (!LIS3DH_WriteReg(LIS3DH_REG_TIME_LIMIT, time_limit & 0x7F))
        return 0;

    if (!LIS3DH_WriteReg(LIS3DH_REG_TIME_LATENCY, latency))
        return 0;

    if (!LIS3DH_WriteReg(LIS3DH_REG_TIME_WINDOW, window))
        return 0;

    // Clear any previous click event.
    if (!LIS3DH_ReadReg(LIS3DH_REG_CLICK_SRC, &dummy))
        return 0;

    // CTRL_REG3 bit 7 routes click to INT1.
    if (mode != LIS3DH_TAP_OFF)
    {
        if (!LIS3DH_WriteReg(LIS3DH_REG_CTRL3, 0x80))
            return 0;
    }

    return 1;
}


// Check whether INT1 is currently HIGH.

static uint8_t LIS3DH_TapAvailable(void)
{
    return GPIO_ReadInputDataBit(GPIOC, LIS3DH_INT1_PIN);
}


// Read and clear the click event.
//
// Returns:
// Bit 6 = click interrupt active
// Bit 5 = double click
// Bit 4 = single click
// Bit 2 = Z axis
// Bit 1 = Y axis
// Bit 0 = X axis
//
// Reading CLICK_SRC clears the latched interrupt.

static uint8_t LIS3DH_ReadTapEvent(void)
{
    uint8_t source = 0;

    if (!LIS3DH_ReadReg(LIS3DH_REG_CLICK_SRC, &source))
        return 0;

    return source;
}


/* =========================================================
   SOFTWARE SHAKE DETECTION
   ========================================================= */

typedef struct {
    int16_t x;
    int16_t y;
    int16_t z;
} LIS3DH_Accel;

typedef struct {

    LIS3DH_Accel previous;

    uint8_t initialized;
    uint8_t cooldown;

} LIS3DH_ShakeState;


// Reset the detector's history.

static void LIS3DH_ShakeReset(LIS3DH_ShakeState *state)
{
    state->previous.x = 0;
    state->previous.y = 0;
    state->previous.z = 0;

    state->initialized = 0;
    state->cooldown = 0;
}


// Check whether a new shake has occurred.
//
// threshold_mg:
//   Minimum summed axis-to-axis acceleration change.
//
// cooldown_samples:
//   Number of new samples to ignore after a shake.
//
// Returns 1 when a shake is detected.
//
// Call repeatedly in your main loop.

static uint8_t LIS3DH_ShakeUpdate(
    LIS3DH_ShakeState *state,
    uint16_t threshold_mg,
    uint8_t cooldown_samples
)
{
    uint8_t status;
    LIS3DH_Accel current;
    int32_t dx, dy, dz;
    uint32_t change;

    if (state == 0)
        return 0;

    // Only process new acceleration data.
    if (!LIS3DH_ReadReg(LIS3DH_REG_STATUS, &status))
        return 0;

    // ZYXDA = new X/Y/Z sample available.
    if (!(status & 0x08))
        return 0;

    if (!LIS3DH_ReadAcceleration(&current.x, &current.y, &current.z))
        return 0;

    // First sample initializes the detector.
    if (!state->initialized)
    {
        state->previous = current;
        state->initialized = 1;
        return 0;
    }

    // Calculate the total change across all axes.
    dx = (int32_t)current.x - state->previous.x;
    dy = (int32_t)current.y - state->previous.y;
    dz = (int32_t)current.z - state->previous.z;

    // Update history before returning.
    state->previous = current;

    // Magnitude of the change (L1 norm).
    change = (uint32_t)((dx < 0 ? -dx : dx) +
                        (dy < 0 ? -dy : dy) +
                        (dz < 0 ? -dz : dz));

    // Prevent repeated triggers from one shake.
    if (state->cooldown > 0)
    {
        state->cooldown--;
        return 0;
    }

    if (change >= threshold_mg)
    {
        state->cooldown = cooldown_samples;
        return 1;
    }

    return 0;
}

#endif /* LIS3DH_HARDWARE_H */