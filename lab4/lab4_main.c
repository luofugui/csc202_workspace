// *****************************************************************************
//   DESIGNER NAME:  Yanxin (Jeff) Luo
//        VERSION:  1.0
//      FILE NAME:  lab4_main.c
//    CREATE DATE:  2026-09-24
//-----------------------------------------------------------------------------
// DESCRIPTION:
//    CSC202 Lab 4: Interfacing to Output Devices (LED Bar and 7-Segment Displays)
//    This program demonstrates output device control using the MSPM0G3507, 
//    including LED bar patterns, binary counting, and 7-segment display 
//    multiplexing (Parts 1 to 6).
//
// HARDWARE / CONNECTIONS:
//    - MCU Platform: TI MSPM0G3507 LaunchPad
//    - LED Bar (LD0-LD7): Connected to GPIO Port A (Pins PA0-PA7)
//    - 7-Segment Display (DIG0-DIG3): Connected to GPIO Port B for Digit Enable
//    - Jumper J18: 
//        * Shorted (ON)  : For Part 1 - Part 3 (LED Bar isolation enabled)
//        * Removed (OFF) : For Part 4 - Part 6 (7-Segment multiplexing enabled)
//
// TIMING REQUIREMENTS:
//    - Part Transition Delay: 2000 ms (2.0 seconds) between each lab part
//    - LED Pattern Delays   : 200 ms - 500 ms depending on the part
//    - 7-Seg Scan Delay     : 2 ms - 5 ms per digit to ensure smooth persistence
//                             of vision without flickering
// *****************************************************************************

#include <stdint.h>
#include <stdbool.h>
#include <ti/devices/msp/msp.h>
#include "LaunchPad.h"
#include "clock.h"

//-----------------------------------------------------------------------------
// Define Symbolic Constants (Avoid Magic Numbers)
//-----------------------------------------------------------------------------
// 7-Segment Font Bitmasks (Active High Segments: DP g f e d c b a)
#define SEG_L               (0x38) // Segments d, e, f
#define SEG_4               (0x66) // Segments b, c, f, g
#define SEG_C               (0x39) // Segments a, d, e, f
#define SEG_A               (0x77) // Segments a, b, c, e, f, g
#define SEG_F               (0x71) // Segments a, e, f, g
#define SEG_E               (0x79) // Segments a, d, e, f, g

// Delays in Milliseconds
#define DELAY_PART_TRANS    (2000) // Delay between parts for demonstration
#define DELAY_1000MS        (1000)
#define DELAY_3000MS        (3000)
#define DELAY_200MS         (200)
#define DELAY_100MS         (100)
#define DELAY_50MS          (50)
#define DELAY_SCAN          (2)    // 2ms scan period for multiplexing

// Bitmask for Part 1 LEDs (LD2, LD3, LD4, LD5 -> Bits 2, 3, 4, 5)
#define PART1_LED_MASK      (0x3C)

// Function Prototypes
void run_lab4_part1(void);
void run_lab4_part2(void);
void run_lab4_part3(void);
void run_lab4_part4(void);
void run_lab4_part5(void);
void run_lab4_part6(void);


//-----------------------------------------------------------------------------
// Main Function
//-----------------------------------------------------------------------------
int main(void)
{
    // 1. Hardware Initialization
    clock_init_40mhz();
    launchpad_gpio_init();
    leds_init();
    seg7_init();

    // 2. Execute Parts Sequentially
    run_lab4_part1();
    msec_delay(DELAY_PART_TRANS);

    run_lab4_part2();
    msec_delay(DELAY_PART_TRANS);

    run_lab4_part3();
    msec_delay(DELAY_PART_TRANS);

    run_lab4_part4();
    msec_delay(DELAY_PART_TRANS);

    run_lab4_part5();
    msec_delay(DELAY_PART_TRANS);

    run_lab4_part6();

    // End loop
    while (1)
    {
        
    }
}


//-----------------------------------------------------------------------------
// Part 1: Turn on LD5 to LD2 for 1 second, ensure 7-seg displays are OFF
//-----------------------------------------------------------------------------
void run_lab4_part1(void)
{
    seg7_off();            // Turn off 7-segment displays
    leds_enable();         // Enable LED bar
    leds_on(PART1_LED_MASK); // Turn on LD2 - LD5
    msec_delay(DELAY_1000MS);
    leds_off();
}


//-----------------------------------------------------------------------------
// Part 2: LED Chaser (LD0 -> LD7 -> LD0) repeat 5 times
//-----------------------------------------------------------------------------
void run_lab4_part2(void)
{
    seg7_off();
    leds_enable();

    for (uint8_t cycle = 0; cycle < 5; cycle++)
    {
        // Forward: LD0 to LD7
        for (int8_t i = LED_BAR_LD0_IDX; i <= LED_BAR_LD7_IDX; i++)
        {
            leds_on(1 << i);
            msec_delay(DELAY_200MS);
        }
        // Backward: LD6 down to LD1
        for (int8_t i = LED_BAR_LD6_IDX; i > LED_BAR_LD0_IDX; i--)
        {
            leds_on(1 << i);
            msec_delay(DELAY_200MS);
        }
    }
    
    led_on(LED_BAR_LD0_IDX);
    msec_delay(DELAY_200MS);

    leds_off();
}


//-----------------------------------------------------------------------------
// Part 3: 8-Bit Binary Counter (0 to 255)
// Round 1: 0.1s delay, Round 2: 0.05s delay
//-----------------------------------------------------------------------------
void run_lab4_part3(void)
{
    seg7_off();
    leds_enable();

    // Round 1 (100ms per count)
    for (uint16_t count = 0; count <= 255; count++)
    {
        leds_on(count);
        msec_delay(DELAY_100MS);
    }

    // Round 2 (50ms per count)
    for (uint16_t count = 0; count <= 255; count++)
    {
        leds_on(count);
        msec_delay(DELAY_50MS);
    }
    leds_off();
}


//-----------------------------------------------------------------------------
// Part 4: Display 'L' on DIG0 for 1 second (LEDs disabled/off)
//-----------------------------------------------------------------------------
void run_lab4_part4(void)
{
    leds_disable();        // Disable LED bar
    seg7_off();            // Clear all digits

    leds_on(SEG_L);        // Drive 'L' segment mask
    seg7_dig_enable(0);    // Enable DIG0
    msec_delay(DELAY_1000MS);
    seg7_off();
}


//-----------------------------------------------------------------------------
// Part 5: Blink '4' on DIG2 (ON 3s, OFF 2s) repeat 4 times
//-----------------------------------------------------------------------------
void run_lab4_part5(void)
{
    leds_disable();

    for (uint8_t i = 0; i < 4; i++)
    {
        // ON for 3 seconds
        leds_on(SEG_4);
        seg7_dig_enable(2); // Enable DIG2
        msec_delay(DELAY_3000MS);

        // OFF for 2 seconds
        seg7_off();
        msec_delay(DELAY_PART_TRANS);
    }
}


//-----------------------------------------------------------------------------
// Part 6: Multiplexed Display "CAFE" on DIG0-DIG3 (Repeat 200 cycles)
// DIG0='C', DIG1='A', DIG2='F', DIG3='E'
//-----------------------------------------------------------------------------
void run_lab4_part6(void)
{
    leds_disable();

    for (uint16_t cycle = 0; cycle < 200; cycle++)
    {
        // DIG0 = 'C'
        seg7_off();
        leds_on(SEG_C);
        seg7_dig_enable(0);
        msec_delay(DELAY_SCAN);

        // DIG1 = 'A'
        seg7_off();
        leds_on(SEG_A);
        seg7_dig_enable(1);
        msec_delay(DELAY_SCAN);

        // DIG2 = 'F'
        seg7_off();
        leds_on(SEG_F);
        seg7_dig_enable(2);
        msec_delay(DELAY_SCAN);

        // DIG3 = 'E'
        seg7_off();
        leds_on(SEG_E);
        seg7_dig_enable(3);
        msec_delay(DELAY_SCAN);
    }
    seg7_off();
}
