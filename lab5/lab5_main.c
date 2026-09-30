// *****************************************************************************
//  DESIGNER NAME:  Yanxin Luo
//      VERSION:  1.0
//    FILE NAME:  lab5_main.c
//  CREATE DATE:  2026-09-28
//-----------------------------------------------------------------------------
// DESCRIPTION:
//   CSC202 Lab 5: Interfacing to Input Devices
//
//   Part 1: Pushbutton controlled 7-segment display
//   Part 2: DIP switch input using a state machine
//   Part 3: 4x4 keypad interfacing
//   Part 4: Keypad controlled LED blinking
// *****************************************************************************

#include <stdint.h>
#include <stdbool.h>

#include <ti/devices/msp/msp.h>
#include "LaunchPad.h"
#include "clock.h"


//-----------------------------------------------------------------------------
// Input Abstraction Macros
//-----------------------------------------------------------------------------

#define IS_PB1_PRESSED()    (is_pb_down(PB1_IDX))
#define IS_S2_PRESSED()     (is_lpsw_down(LP_SW2_IDX))
#define READ_DIP_SW()       (dipsw_read())


//-----------------------------------------------------------------------------
// Symbolic Constants
//-----------------------------------------------------------------------------

// Seven-segment pattern for digit 3
#define SEG_3               (0x4F)

// Seven-segment digit indexes
#define DIGIT0              (SEG7_DIG0_ENABLE_IDX)
#define DIGIT2              (SEG7_DIG2_ENABLE_IDX)

// Delays
#define DELAY_PART_TRANS    (500)
#define DELAY_DEBOUNCE      (10)
#define DELAY_500MS         (500)

// Number of operations
#define PART1_MAX_CYCLES    (3)
#define PART2_MAX_CYCLES    (3)
#define PART3_MAX_PRESSES   (8000)
#define PART4_MAX_PRESSES   (4)


//-----------------------------------------------------------------------------
// Part 2 State Machine
//-----------------------------------------------------------------------------

typedef enum
{
    GET_LOW,
    GET_HIGH,
    DISPLAY
} dip_state_t;


//-----------------------------------------------------------------------------
// Function Prototypes
//-----------------------------------------------------------------------------

void run_lab5_part1(void);
void run_lab5_part2(void);
void run_lab5_part3(void);
void run_lab5_part4(void);


//-----------------------------------------------------------------------------
// Main
//-----------------------------------------------------------------------------

int main(void)
{
    // Initialize hardware
    clock_init_40mhz();
    launchpad_gpio_init();

    lp_leds_init();

    leds_init();
    seg7_init();
    lpsw_init();
    dipsw_init();
    keypad_init();


    // // Part 1
    // run_lab5_part1();

    // msec_delay(DELAY_PART_TRANS);


    // // Part 2
    // run_lab5_part2();

    // msec_delay(DELAY_PART_TRANS);


    // Part 3
    run_lab5_part3();

    msec_delay(DELAY_PART_TRANS);


    // // Part 4
    // run_lab5_part4();


    // // Final cleanup
    // seg7_off();
    // leds_off();

    while (1)
    {

    }
}


// *****************************************************************************
// PART 1
//
// PB1 toggles the number 3 on DIG0.
//
// First press  -> display 3
// Second press -> display off
//
// Three complete ON/OFF cycles.
// *****************************************************************************

void run_lab5_part1(void)
{
    uint8_t press_count = 0;
    bool display_on = false;


    seg7_off();
    leds_off();


    while (press_count < (PART1_MAX_CYCLES * 2))
    {
        // Wait for PB1 press
        if (IS_PB1_PRESSED())
        {
            // Debounce
            msec_delay(DELAY_DEBOUNCE);

            // Confirm the press
            if (IS_PB1_PRESSED())
            {
                // Toggle display state
                display_on = !display_on;

                if (display_on)
                {
                    seg7_on(SEG_3, DIGIT0);
                }
                else
                {
                    seg7_off();
                }

                press_count++;

                // Wait for PB1 release
                while (IS_PB1_PRESSED())
                {
                }

                // Debounce release
                msec_delay(DELAY_DEBOUNCE);
            }
        }
    }


    // Cleanup
    seg7_off();
    leds_off();
}


// *****************************************************************************
// PART 2
//
// GET_LOW:
//     Read SW1-1 through SW1-4.
//     These bits control D through A.
//
// GET_HIGH:
//     Read SW1-2 through SW1-4.
//     These three bits control G through E.
//
// DISPLAY:
//     Display the combined seven-bit value.
//
// PB1:
//     Not pressed -> DIG0
//     Pressed     -> DIG2
//
// S2:
//     GET_LOW  -> GET_HIGH
//     GET_HIGH -> DISPLAY
//     DISPLAY  -> GET_LOW
// *****************************************************************************

void run_lab5_part2(void)
{
    dip_state_t current_state = GET_LOW;

    uint8_t low_nibble = 0;
    uint8_t high_nibble = 0;
    uint8_t combined_mask = 0;

    uint8_t cycles_completed = 0;

    seg7_off();
    leds_off();

    while (cycles_completed < PART2_MAX_CYCLES)
    {
        switch (current_state)
        {
            case GET_LOW:

                // First read:
                // SW1-1 -> D
                // SW1-2 -> C
                // SW1-3 -> B
                // SW1-4 -> A
                low_nibble = READ_DIP_SW() & 0x0F;

                if (IS_S2_PRESSED())
                {
                    msec_delay(DELAY_DEBOUNCE);

                    if (IS_S2_PRESSED())
                    {
                        while (IS_S2_PRESSED())
                        {
                        }

                        msec_delay(DELAY_DEBOUNCE);

                        current_state = GET_HIGH;
                    }
                }

                break;


            case GET_HIGH:

                // Second read:
                // SW1-1 -> unused
                // SW1-2 -> G
                // SW1-3 -> F
                // SW1-4 -> E
                //
                // dipsw_read() already maps:
                // SW1-2 -> bit2
                // SW1-3 -> bit1
                // SW1-4 -> bit0
                high_nibble = (READ_DIP_SW() << 4) & 0xF0;//0x07

                if (IS_S2_PRESSED())
                {
                    msec_delay(DELAY_DEBOUNCE);

                    if (IS_S2_PRESSED())
                    {
                        while (IS_S2_PRESSED())
                        {
                        }

                        msec_delay(DELAY_DEBOUNCE);

                        // Put G,F,E into bits 6,5,4
                        // combined_mask =
                        //     (uint8_t)((high_nibble << 4) |
                        //               low_nibble);
                        combined_mask = high_nibble  | low_nibble;
                        current_state = DISPLAY;
                    }
                }

                break;


            case DISPLAY:

                // PB1 pressed  -> DIG2
                // PB1 released -> DIG0
                if (IS_PB1_PRESSED())
                {
                    seg7_on(combined_mask, DIGIT2);
                }
                else
                {
                    seg7_on(combined_mask, DIGIT0);
                }

                // Press S2 to start a new entry
                if (IS_S2_PRESSED())
                {
                    msec_delay(DELAY_DEBOUNCE);

                    if (IS_S2_PRESSED())
                    {
                        while (IS_S2_PRESSED())
                        {
                        }

                        msec_delay(DELAY_DEBOUNCE);

                        seg7_off();
                        leds_off();

                        cycles_completed++;
                        current_state = GET_LOW;
                    }
                }

                break;


            default:

                current_state = GET_LOW;

                break;
        }
    }

    seg7_off();
    leds_off();
}


// *****************************************************************************
// PART 3
//
// Read eight keypad presses.
//
// getkey_pressed() returns a value from 0 through 15.
//
// The returned value is displayed on the LED bar in binary.
//
// The LED pattern remains after the key is released.
//
// wait_no_key_pressed() prevents one long key press from being counted
// multiple times.
// *****************************************************************************

void run_lab5_part3(void)
{
    uint8_t i;
    uint8_t key_value;


    // Seven-segment displays must be off.
    seg7_off();

    // LEDs initially off.
    leds_off();

    leds_enable();
    for (i = 0; i < PART3_MAX_PRESSES; i++)
    {
        // Wait until a key is pressed.
        key_value = getkey_pressed();


        // Display key value in binary on LED bar.
        leds_on(key_value);


        // Wait until the key is released.
        wait_no_key_pressed();
    }


    // Cleanup
    leds_off();
    seg7_off();
}


// *****************************************************************************
// PART 4
//
// Read four keypad values.
//
// The value 0-F determines the number of LED flashes.
//
// Each flash:
//     ON  = 500 ms
//     OFF = 500 ms
//
// Additional keypad input is ignored while LEDs are flashing.
// *****************************************************************************

void run_lab5_part4(void)
{
    uint8_t i;
    uint8_t flash;
    uint8_t blink_count;


    // Seven-segment displays must be off.
    seg7_off();

    leds_off();


    for (i = 0; i < PART4_MAX_PRESSES; i++)
    {
        // Wait for a keypad press.
        blink_count = getkey_pressed();


        // Wait until key is released.
        wait_no_key_pressed();


        // Ignore keypad while flashing.
        for (flash = 0; flash < blink_count; flash++)
        {
            // LEDs ON
            leds_on(0xFF);

            msec_delay(DELAY_500MS);


            // LEDs OFF
            leds_off();

            msec_delay(DELAY_500MS);
        }
    }


    // Cleanup
    leds_off();
    seg7_off();
}
