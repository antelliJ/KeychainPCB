// yea gpt got this
// I'm not quite sure why it wanted to bitbang and do this in software when there are i2c libraries...
// I still don't quite understand how this works so I'll just generate a hardware centered implementation

#ifndef LIS3DH_HELPERS_H
#define LIS3DH_HELPERS_H

#include "debug.h"
#include <stdint.h>

/* =========================================================
   CONFIGURATION
   ========================================================= */

// Change to 0x19 if SA0 is connected HIGH.
// SA0 LOW = 0x18.
#define LIS3DH_I2C_ADDR       0x18U

// I2C connections
#define LIS3DH_SDA_PIN       GPIO_Pin_1  // PC1
#define LIS3DH_SCL_PIN       GPIO_Pin_2  // PC2

// Interrupt connection
#define LIS3DH_INT1_PIN      GPIO_Pin_6  // PC6

#define LIS3DH_I2C_DELAY     6U


/* =========================================================
   REGISTER DEFINITIONS
   ========================================================= */

#define LIS3DH_REG_WHO_AM_I      0x0F

#define LIS3DH_REG_CTRL1         0x20
#define LIS3DH_REG_CTRL2         0x21
#define LIS3DH_REG_CTRL3         0x22
#define LIS3DH_REG_CTRL4         0x23

#define LIS3DH_REG_STATUS        0x27

#define LIS3DH_REG_OUT_X_L       0x28

#define LIS3DH_REG_INT1_CFG      0x30
#define LIS3DH_REG_INT1_SRC      0x31

#define LIS3DH_REG_CLICK_CFG     0x38
#define LIS3DH_REG_CLICK_SRC     0x39
#define LIS3DH_REG_CLICK_THS     0x3A
#define LIS3DH_REG_TIME_LIMIT    0x3B
#define LIS3DH_REG_TIME_LATENCY  0x3C
#define LIS3DH_REG_TIME_WINDOW   0x3D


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


/* =========================================================
   ACCELERATION DATA STRUCTURE
   ========================================================= */

// Values are in approximately milligravity (mg).
// Positive and negative values indicate acceleration
// along the corresponding sensor axis.

typedef struct {
    int16_t x;
    int16_t y;
    int16_t z;
} LIS3DH_Accel;

uint8_t *visualError;

/* =========================================================
   SOFTWARE I2C LOW LEVEL FUNCTIONS
   ========================================================= */

// The pins are configured as open-drain outputs.
// HIGH releases the line; external pull-ups pull it HIGH.

static void LIS3DH_SDA(uint8_t high)
{
    if (high)
        GPIO_SetBits(GPIOC, LIS3DH_SDA_PIN);
    else
        GPIO_ResetBits(GPIOC, LIS3DH_SDA_PIN);
}


static void LIS3DH_SCL(uint8_t high)
{
    if (high)
        GPIO_SetBits(GPIOC, LIS3DH_SCL_PIN);
    else
        GPIO_ResetBits(GPIOC, LIS3DH_SCL_PIN);
}


// Wait for SCL to actually become HIGH.
// This also allows for I2C clock stretching.

static uint8_t LIS3DH_WaitSCL(void)
{
    uint16_t timeout = 1000;

    while (!GPIO_ReadInputDataBit(
        GPIOC, LIS3DH_SCL_PIN))
    {
        if (--timeout == 0)
            return 0;

        Delay_Us(1);
    }

    return 1;
}


static uint8_t LIS3DH_I2C_Start(void)
{
    LIS3DH_SDA(1);
    LIS3DH_SCL(1);

    if (!LIS3DH_WaitSCL())
        return 0;

    Delay_Us(LIS3DH_I2C_DELAY);

    LIS3DH_SDA(0);
    Delay_Us(LIS3DH_I2C_DELAY);

    LIS3DH_SCL(0);

    return 1;
}


static void LIS3DH_I2C_Stop(void)
{
    LIS3DH_SDA(0);
    Delay_Us(LIS3DH_I2C_DELAY);

    LIS3DH_SCL(1);
    LIS3DH_WaitSCL();

    Delay_Us(LIS3DH_I2C_DELAY);

    LIS3DH_SDA(1);
    Delay_Us(LIS3DH_I2C_DELAY);
}


// Write one byte and return 1 if the sensor acknowledges.


static uint8_t LIS3DH_I2C_WriteByteEx(
    uint8_t data,
    uint8_t *ack
)
{
    // Send 8 bits, MSB first.
    for (uint8_t i = 0; i < 8; i++)
    {
        // Set SDA while SCL is LOW.
        LIS3DH_SDA((data & 0x80) != 0);

        Delay_Us(LIS3DH_I2C_DELAY);

        // Raise SCL.
        LIS3DH_SCL(1);

        if (!LIS3DH_WaitSCL())
        {
            LIS3DH_SCL(0);
            LIS3DH_SDA(1);
            *visualError = 1; 
            return 0;  // Bus failure
        }

        Delay_Us(LIS3DH_I2C_DELAY);

        LIS3DH_SCL(0);

        data <<= 1;
    }

    // Release SDA so the slave can acknowledge.
    LIS3DH_SDA(1);

    Delay_Us(LIS3DH_I2C_DELAY);

    // Generate the ACK clock.
    LIS3DH_SCL(1);

    if (!LIS3DH_WaitSCL())
    {
        LIS3DH_SCL(0);
        *visualError = 2; 
        return 0;
    }

    Delay_Us(LIS3DH_I2C_DELAY);

    // Read ACK while SCL is HIGH.
    *ack = !GPIO_ReadInputDataBit(
        GPIOC,
        LIS3DH_SDA_PIN
    );

    // Finish ACK clock.
    LIS3DH_SCL(0);

    // Ensure SDA is released.
    LIS3DH_SDA(1);

    return 1;  // Byte transmission completed
}


// Compatibility wrapper for existing code.
static uint8_t LIS3DH_I2C_WriteByte(uint8_t data)
{
    uint8_t ack = 0;

    if (!LIS3DH_I2C_WriteByteEx(data, &ack))
        // *visualError = 9; 
        return 0;
    return ack;
}



// Read one byte.
// ack = 1 sends ACK (more bytes follow).
// ack = 0 sends NACK (last byte).

static uint8_t LIS3DH_I2C_ReadByte(uint8_t ack)
{
    uint8_t data = 0;

    LIS3DH_SDA(1);

    for (uint8_t i = 0; i < 8; i++)
    {
        data <<= 1;

        LIS3DH_SCL(1);

        if (!LIS3DH_WaitSCL())
        {
            LIS3DH_SCL(0);
            return data;
        }

        Delay_Us(LIS3DH_I2C_DELAY);

        if (GPIO_ReadInputDataBit(
            GPIOC, LIS3DH_SDA_PIN))
        {
            data |= 1;
        }

        LIS3DH_SCL(0);

        Delay_Us(LIS3DH_I2C_DELAY);
    }

    // Send ACK or NACK
    LIS3DH_SDA(ack ? 0 : 1);

    LIS3DH_SCL(1);
    LIS3DH_WaitSCL();

    Delay_Us(LIS3DH_I2C_DELAY);

    LIS3DH_SCL(0);
    LIS3DH_SDA(1);

    return data;
}

static uint8_t LIS3DH_I2C_BusReady(void)
{
    LIS3DH_SDA(1);
    LIS3DH_SCL(1);

    if (!LIS3DH_WaitSCL())
        return 0;

    Delay_Us(10);

    uint8_t sda = GPIO_ReadInputDataBit(
        GPIOC, LIS3DH_SDA_PIN
    );

    uint8_t scl = GPIO_ReadInputDataBit(
        GPIOC, LIS3DH_SCL_PIN
    );

    return (sda && scl);
}


/* =========================================================
   REGISTER ACCESS
   ========================================================= */

// Return 1 on success, 0 on I2C failure.

static uint8_t LIS3DH_WriteReg(
    uint8_t reg,
    uint8_t value
)
{
    if (!LIS3DH_I2C_Start())
        return 0;

    if (!LIS3DH_I2C_WriteByte(
        LIS3DH_I2C_ADDR << 1))
    {
        LIS3DH_I2C_Stop();
        return 0;
    }

    if (!LIS3DH_I2C_WriteByte(reg))
    {
        LIS3DH_I2C_Stop();
        return 0;
    }

    if (!LIS3DH_I2C_WriteByte(value))
    {
        LIS3DH_I2C_Stop();
        return 0;
    }

    LIS3DH_I2C_Stop();

    return 1;
}


static uint8_t LIS3DH_ReadReg(
    uint8_t reg,
    uint8_t *value
)
{
    if (!LIS3DH_I2C_Start())
        
        return 0;

    if (!LIS3DH_I2C_WriteByte(
        LIS3DH_I2C_ADDR << 1))
    {
        *visualError = 9; 
        LIS3DH_I2C_Stop();
        return 0;
    }

    if (!LIS3DH_I2C_WriteByte(reg))
    {
        LIS3DH_I2C_Stop();
        return 0;
    }

    // Repeated START
    if (!LIS3DH_I2C_Start())
    {
        LIS3DH_I2C_Stop();
        return 0;
    }

    if (!LIS3DH_I2C_WriteByte(
        (LIS3DH_I2C_ADDR << 1) | 1U))
    {
        LIS3DH_I2C_Stop();
        return 0;
    }

    *value = LIS3DH_I2C_ReadByte(0);

    LIS3DH_I2C_Stop();

    return 1;
}


// Burst read.
// LIS3DH auto-increment is enabled by setting bit 7
// of the register address.

static uint8_t LIS3DH_ReadRegs(
    uint8_t reg,
    uint8_t *buffer,
    uint8_t count
)
{
    if (count == 0)
        return 0;

    if (!LIS3DH_I2C_Start())
        return 0;

    if (!LIS3DH_I2C_WriteByte(
        LIS3DH_I2C_ADDR << 1))
    {
        LIS3DH_I2C_Stop();
        return 0;
    }

    if (!LIS3DH_I2C_WriteByte(reg | 0x80))
    {
        LIS3DH_I2C_Stop();
        return 0;
    }

    if (!LIS3DH_I2C_Start())
    {
        LIS3DH_I2C_Stop();
        return 0;
    }

    if (!LIS3DH_I2C_WriteByte(
        (LIS3DH_I2C_ADDR << 1) | 1U))
    {
        LIS3DH_I2C_Stop();
        return 0;
    }

    for (uint8_t i = 0; i < count; i++)
    {
        buffer[i] = LIS3DH_I2C_ReadByte(
            i < (count - 1)
        );
    }

    LIS3DH_I2C_Stop();

    return 1;
}


/* =========================================================
   SENSOR INITIALIZATION
   ========================================================= */

// Call once during startup.
//
// Configures:
// - 100 Hz output data rate
// - XYZ acceleration enabled
// - High-resolution 12-bit mode
// - +/-2g measurement range
// - Block data update enabled
//
// Returns 1 if a valid LIS3DH is detected.

static uint8_t LIS3DH_Init(uint8_t *visualErrorPassed)
{
    visualError = visualErrorPassed;

    // Enable GPIOC.
    RCC_APB2PeriphClockCmd(
        RCC_APB2Periph_GPIOC,
        ENABLE
    );

    // Preload output latches HIGH before enabling outputs.
    GPIO_SetBits(
        GPIOC,
        LIS3DH_SDA_PIN | LIS3DH_SCL_PIN
    );

    // Configure I2C pins as open-drain.
    GPIO_InitTypeDef gpio = {0};

    gpio.GPIO_Pin =
        LIS3DH_SDA_PIN | LIS3DH_SCL_PIN;

    gpio.GPIO_Mode = GPIO_Mode_Out_OD;
    gpio.GPIO_Speed = GPIO_Speed_10MHz;

    GPIO_Init(GPIOC, &gpio);

    // Release both lines.
    LIS3DH_SDA(1);
    LIS3DH_SCL(1);

    Delay_Ms(2);

    if (!LIS3DH_I2C_BusReady())
    {
        // I2C bus isn't idle.
        return 0;
    }


    // INT1 is active HIGH by default.
    gpio.GPIO_Pin = LIS3DH_INT1_PIN;
    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;

    GPIO_Init(GPIOC, &gpio);


    // Allow sensor startup.
    Delay_Ms(10);


    // Check device ID.
    uint8_t id = 0;

    if (!LIS3DH_ReadReg(
        LIS3DH_REG_WHO_AM_I, &id))
    {
        // *visualError = 2;
        return 0;
    }

    // LIS3DH WHO_AM_I should be 0x33.
    if (id != 0x33)
        *visualError = 3;
        return 0;



    // Keep the accelerometer powered down while
    // configuring its operating registers.

    if (!LIS3DH_WriteReg(
        LIS3DH_REG_CTRL1, 0x00))
        *visualError = 4;
        return 0;

    // Disable high-pass filtering.
    if (!LIS3DH_WriteReg(
        LIS3DH_REG_CTRL2, 0x00))
        *visualError = 5;
        return 0;

    // INT1 routing initially disabled.
    if (!LIS3DH_WriteReg(
        LIS3DH_REG_CTRL3, 0x00))
        *visualError = 6;
        return 0;

    // BDU = 1, HR = 1, FS = +/-2g.
    if (!LIS3DH_WriteReg(
        LIS3DH_REG_CTRL4, 0x88))
        *visualError = 7;
        return 0;

    // Enable 100 Hz and all three axes.
    if (!LIS3DH_WriteReg(
        LIS3DH_REG_CTRL1, 0x57))
        *visualError = 8;
        return 0;


    // Wait for initial acceleration samples.
    Delay_Ms(20);

    return 1;
}


/* =========================================================
   ACCELERATION READING
   ========================================================= */

// Read all three axes.
//
// In the configured high-resolution +/-2g mode,
// one returned count is approximately 1 mg.

static uint8_t LIS3DH_ReadAcceleration(
    LIS3DH_Accel *accel
)
{
    if (accel == 0)
        return 0;

    uint8_t buffer[6];

    if (!LIS3DH_ReadRegs(
        LIS3DH_REG_OUT_X_L, buffer, 6))
    {
        return 0;
    }

    // Combine little-endian 16-bit values.
    // The 12-bit measurements are left-justified.
    int16_t x = (int16_t)(
        ((uint16_t)buffer[1] << 8) | buffer[0]
    );

    int16_t y = (int16_t)(
        ((uint16_t)buffer[3] << 8) | buffer[2]
    );

    int16_t z = (int16_t)(
        ((uint16_t)buffer[5] << 8) | buffer[4]
    );

    accel->x = x / 16;
    accel->y = y / 16;
    accel->z = z / 16;

    return 1;
}


/* =========================================================
   BUILT-IN TAP DETECTION
   ========================================================= */

// Configure single/double-click detection.
//
// threshold: hardware threshold, 0-127.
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
    if (!LIS3DH_WriteReg(
        LIS3DH_REG_CTRL3, 0x00))
        return 0;

    // Enable the selected axes and click types.
    if (!LIS3DH_WriteReg(
        LIS3DH_REG_CLICK_CFG, click_cfg))
        return 0;

    // Bit 7 = latch click interrupt until CLICK_SRC
    // is read. Bits 6:0 = sensitivity threshold.
    if (!LIS3DH_WriteReg(
        LIS3DH_REG_CLICK_THS,
        0x80 | (threshold & 0x7F)))
        return 0;

    if (!LIS3DH_WriteReg(
        LIS3DH_REG_TIME_LIMIT,
        time_limit & 0x7F))
        return 0;

    if (!LIS3DH_WriteReg(
        LIS3DH_REG_TIME_LATENCY, latency))
        return 0;

    if (!LIS3DH_WriteReg(
        LIS3DH_REG_TIME_WINDOW, window))
        return 0;

    // Clear any previous click event.
    uint8_t dummy;
    LIS3DH_ReadReg(LIS3DH_REG_CLICK_SRC, &dummy);

    // CTRL_REG3 bit 7 routes click to INT1.
    if (mode != LIS3DH_TAP_OFF)
    {
        if (!LIS3DH_WriteReg(
            LIS3DH_REG_CTRL3, 0x80))
            return 0;
    }

    return 1;
}


// Check whether INT1 is currently HIGH.

static uint8_t LIS3DH_TapAvailable(void)
{
    return GPIO_ReadInputDataBit(
        GPIOC, LIS3DH_INT1_PIN
    );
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

    if (!LIS3DH_ReadReg(
        LIS3DH_REG_CLICK_SRC, &source))
    {
        return 0;
    }

    return source;
}


/* =========================================================
   SOFTWARE SHAKE DETECTION
   ========================================================= */

typedef struct {

    LIS3DH_Accel previous;

    uint8_t initialized;
    uint8_t cooldown;

} LIS3DH_ShakeState;


// Reset the detector's history.

static void LIS3DH_ShakeReset(
    LIS3DH_ShakeState *state
)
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
    if (state == 0)
        return 0;

    uint8_t status;

    // Only process new acceleration data.
    if (!LIS3DH_ReadReg(
        LIS3DH_REG_STATUS, &status))
        return 0;

    // ZYXDA = new X/Y/Z sample available.
    if (!(status & 0x08))
        return 0;

    LIS3DH_Accel current;

    if (!LIS3DH_ReadAcceleration(&current))
        return 0;


    // First sample initializes the detector.
    if (!state->initialized)
    {
        state->previous = current;
        state->initialized = 1;

        return 0;
    }


    // Calculate the total change across all axes.
    int32_t dx =
        (int32_t)current.x - state->previous.x;

    int32_t dy =
        (int32_t)current.y - state->previous.y;

    int32_t dz =
        (int32_t)current.z - state->previous.z;


    // Update history before returning.
    state->previous = current;


    // Magnitude of the change (L1 norm).
    uint32_t change =
        (dx < 0 ? -dx : dx) +
        (dy < 0 ? -dy : dy) +
        (dz < 0 ? -dz : dz);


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

#endif
