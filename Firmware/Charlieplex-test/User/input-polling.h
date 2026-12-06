// Logic to poll for inputs

/* Use:
- Input_init 
- Input_poll > remember to call often, like ~10ms
- e = Input_take -> doesn't use i2c so fast
- if (input_pending()) > quick and easy flag to exit sequence early
*/

#include <stdint.h>


#define SHAKE_THRESHOLD_MG 350
#define SHAKE_COOLDOWN_SAMPLES 20

// polls until this amt between 2nd tap to choose to register as a single tap or no
#define DOUBLE_TAP_WAIT_POLL 40

// shaking appears as taps for several moments, wait this long
#define TAP_BLOCK_POLL 30


typedef enum {
    IE_NONE = 0,
    IE_TAP_SINGLE, // low priority
    IE_TAP_DOUBLE,
    IE_SHAKE, // high priority
} InputEvent;

static LIS3DH_ShakeState input_shake;
static InputEvent input_pending = IE_NONE;
static uint8_t input_single_wait = 0;
static uint8_t input_tap_block = 0;

static void Input_Init(void) {
    LIS3DH_ShakeReset(&input_shake);
    input_pending = IE_NONE;
    input_single_wait = 0;
    input_tap_block = 0;
}


// upgrade pending event if high priority
static void Input_Post(InputEvent e) {
    if (e > input_pending) input_pending = e;
}

static uint8_t Input_Pending(void) {
    return (uint8_t)(input_pending != IE_NONE);
}

static InputEvent Input_Consume(void) {
    InputEvent e = input_pending;
    input_pending = IE_NONE;
    return e;
}


// This should run like every 10ms to poll inputs
static void Input_Poll(void) {
    uint8_t ie;


    if (LIS3DH_ShakeUpdate(&input_shake, SHAKE_THRESHOLD_MG, SHAKE_COOLDOWN_SAMPLES)) {
        Input_Post(IE_SHAKE);
        input_tap_block = TAP_BLOCK_POLL;
        input_single_wait = 0;
        (void)LIS3DH_ReadTapEvent(); // clears latch as well
        return;
    }

    if (LIS3DH_TapAvailable()) {
        ie = LIS3DH_ReadTapEvent(); // clears latch as well

        if (input_tap_block == 0 && (ie & LIS3DH_CLICK_ACTIVE)) {
            // check double first
            if (ie & LIS3DH_CLICK_DOUBLE) {
                input_single_wait = 0;
                Input_Post(IE_TAP_DOUBLE);
            } else if (ie & LIS3DH_CLICK_SINGLE) {
                // give short hold before actually declaring it a single click, could be a double
                input_single_wait = DOUBLE_TAP_WAIT_POLL;
            }
        }
    }

    if (input_tap_block > 0) input_tap_block--;

    // wait is up, count as single tap
    if (input_single_wait > 0 && --input_single_wait == 0) Input_Post(IE_TAP_SINGLE);
}


// version of delay that should allow for input to be polled during downtime
static void Delay_Ms_Poll(uint32_t ms) {
    while (ms >= 10U) {
        Delay_Ms(10);
        Input_Poll();
        ms -= 10U;
    }
    if (ms) Delay_Ms(ms);
}