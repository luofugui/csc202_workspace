/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab6_main.c
 * CREATE DATE:    2026-10-06
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 6: Interfacing to Liquid Crystal Display (LCD).
 *   Implements character and numeric LCD formatting, dynamic LCD countdown
 *   timer logic, and interactive ASCII entry via matrix keypad scan with
 *   debounced push button controls.
 *
 *   - Part 1: Sequential character rendering ('A'-'Z') with line wrapping.
 *   - Part 2: Centered 32-bit, 16-bit, and 8-bit integer display tests.
 *   - Part 3: Countdown timer (100 to 0) with PB1 reset and PB2 pause/exit.
 *   - Part 4: Interactive keypad entry with non-blocking scan & auto-wrap.
 *
 * HARDWARE INTERACTIONS:
 *   - HD44780 LCD: Line 1 (0x00) & Line 2 (0x40) display addresses.
 *   - Push Buttons: PB1 (Reset/Clear) and PB2 (Advance/Stop/Pause).
 *   - Keypad: 4x4 matrix scanned non-blockingly for hexadecimal input.
 *   - On-board LEDs & 7-Segment Display: Explicitly disabled in Part 4.
 *
 * TIMING CONSIDERATIONS:
 *   - 200 ms software delay interval used for Part 3 countdown timer updates.
 *   - Debounce delay applied during switch scanning and keypad validation.
 ******************************************************************************/

#include <stdbool.h>
#include <stdint.h>

#include "LaunchPad.h"
#include "clock.h"
#include "lcd1602.h"
#include <ti/devices/msp/msp.h>

//-----------------------------------------------------------------------------
// Input Abstraction Macros
//-----------------------------------------------------------------------------

#define IS_PB1_PRESSED() (is_pb_down(PB1_IDX))
#define IS_PB2_PRESSED() (is_pb_down(PB2_IDX))
#define READ_DIP_SW() (dipsw_read())

//-----------------------------------------------------------------------------
// Symbolic Constants
//-----------------------------------------------------------------------------

// Delays
#define DELAY_PART_TRANS (500)
#define DELAY_DEBOUNCE (10)
#define DELAY_500MS (500)
#define DELAY_200MS (200)

// Number of operations
#define PART1_MAX_CYCLES (3)
#define PART2_MAX_CYCLES (3)
#define PART3_MAX_PRESSES (8)
#define PART4_MAX_PRESSES (4)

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

void run_lab6_part1(void);
void run_lab6_part2(void);
void run_lab6_part3(void);
void run_lab6_part4(void);
void wait_for_pb_pressed(int8_t idx);
void wait_for_pb_released(int8_t idx);

//-----------------------------------------------------------------------------
// Main
//-----------------------------------------------------------------------------

int main(void)
{
  // Initialize hardware
  clock_init_40mhz();
  launchpad_gpio_init();
  I2C_mstr_init();
  lcd1602_init();
  keypad_init();
  lcd_clear();
  dipsw_init(); //  GPIO

  // Part 2 ~ Part 4 request：turnoff other devices.
  leds_off();
  leds_disable();
  seg7_off();
  // Part 1
  run_lab6_part1();
  msec_delay(DELAY_PART_TRANS);
  run_lab6_part2();
  msec_delay(DELAY_PART_TRANS);
  run_lab6_part3();
  msec_delay(DELAY_PART_TRANS);
  run_lab6_part4();

  while (1)
  {
  }
}

/**
 * @brief  Executes Lab 6 Part 1: Sequential Character Display.
 *         Clears the LCD and displays uppercase letters 'A' through 'Z' across
 *         two lines (wrapping to line 2 starting at letter 'P'). Blocks and
 *         waits for PB2 press and release before exiting.
 *
 * @param  None
 * @return None
 */
void run_lab6_part1()
{
  int16_t letter;
  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  for (letter = 'A'; letter <= 'Z'; letter++)
  {
    lcd_write_char(letter);
    if (letter == 'P')
    {
      lcd_set_ddram_addr(LCD_LINE2_ADDR);
    }
  }

  wait_for_pb_pressed(PB2_IDX);
  wait_for_pb_released(PB2_IDX);
}

/**
 * @brief  Executes Lab 6 Part 2: Formatted Number Display Test.
 *         Demonstrates centered display of 32-bit, 16-bit, and 8-bit integers
 *         on the LCD, stepping through each stage via PB1 presses. Displays a
 *         completion prompt and blocks until PB2 is pressed and released.
 *
 * @param  None
 * @return None
 */
void run_lab6_part2()
{
  // clear the lcd firstly
  lcd_clear();
  // 2. display 32-bit number center to first line.
  lcd_set_ddram_addr(LCD_LINE1_ADDR + 3);
  lcd_write_quadbyte(1234567890);

  // 3. waiting for Pb1press
  wait_for_pb_pressed(PB1_IDX);
  wait_for_pb_released(PB1_IDX);

  // 4. display 16-bit (1234) center of second line
  lcd_set_ddram_addr(LCD_LINE2_ADDR + 5);
  lcd_write_doublebyte(1234);

  // 5.waiting for PB1 press
  wait_for_pb_pressed(PB1_IDX);
  lcd_clear();
  wait_for_pb_released(PB1_IDX);

  // 6. clean screen and center display 8-bit (123)to first line.
  lcd_set_ddram_addr(LCD_LINE1_ADDR + 6);
  lcd_write_byte(123);

  // 7. waiting for third press
  wait_for_pb_pressed(PB1_IDX);
  lcd_clear();
  wait_for_pb_released(PB1_IDX);

  // 8. clean screen and display the info.
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string("Part 2 Done.");
  lcd_set_ddram_addr(LCD_LINE2_ADDR);
  lcd_write_string("Press Pb2.");

  // --- Wait for PB2 press then release to enter Part 3 ---
  wait_for_pb_pressed(PB2_IDX);
  wait_for_pb_released(PB2_IDX);
}

/**
 * @brief  Executes Lab 6 Part 3: Countdown Timer with Push Button Controls.
 *         Decrements a counter from 100 down to 0 on the LCD at 200 ms
 * intervals. Pressing PB1 resets the counter to 100. Pressing PB2 stops the
 * timer, displays completion status, and waits for a second PB2 press/release
 * to proceed.
 *
 * @param  None
 * @return None
 */
void run_lab6_part3()
{
  int16_t blink_count = 100;
  for (int16_t idx = blink_count; idx >= 0; idx--)
  {
    lcd_clear();
    lcd_set_ddram_addr(LCD_LINE1_ADDR + 4);
    lcd_write_doublebyte(idx);

    if (IS_PB1_PRESSED() || idx == 0)
    {
      idx = blink_count + 1;
    }
    if (IS_PB2_PRESSED())
    {
      wait_for_pb_pressed(PB2_IDX);
      lcd_clear();
      lcd_set_ddram_addr(LCD_LINE1_ADDR);
      lcd_write_string("Part 3 Done.");

      // --- Display prompt and wait for next PB2 press to enter Part 4 ---
      lcd_set_ddram_addr(LCD_LINE2_ADDR);
      lcd_write_string("Press Pb2.");

      wait_for_pb_released(PB2_IDX); // Wait for current PB2 press release
      wait_for_pb_pressed(PB2_IDX);  // Wait for next PB2 press
      wait_for_pb_released(PB2_IDX); // Wait for release before starting Part 4
      break;
    }
    msec_delay(DELAY_200MS);
  }
}

/**
 * @brief  Executes Lab 6 Part 4: Interactive Keypad Entry System.
 *         Scans for keypad presses non-blockingly and renders hex characters on
 *         the LCD sequentially up to 32 characters (16 per line) with
 * auto-clear wrapping. PB1 clears display and resets position. PB2 stops
 * execution, displays "Program Stopped", and blocks until a second PB2 press
 * confirms exit.
 *
 * @param  None
 * @return None
 */
void run_lab6_part4(void)
{
  bool    done    = false;
  uint8_t count   = 0; // track char index (0 to 31)
  uint8_t key_val = NO_KEY_PRESSED;

  // turn off leds and 7-seg
  leds_off();
  leds_disable();
  seg7_off();

  // clear lcd at start
  lcd_clear();

  while (!done)
  {
    // -------------------------------------------------------------
    // 1. check PB2: stop program
    // -------------------------------------------------------------
    if (IS_PB2_PRESSED())
    {
      wait_for_pb_pressed(PB2_IDX); // Wait for press debounce
      lcd_clear();

      // Print string to LCD first
      lcd_set_ddram_addr(LCD_LINE1_ADDR);
      lcd_write_string("Program Stopped");

      wait_for_pb_released(PB2_IDX); // Wait for current PB2 press release

      // Block and wait here to prevent immediate exit and screen clear
      wait_for_pb_pressed(PB2_IDX);  // Press PB2 again to confirm exit
      wait_for_pb_released(PB2_IDX); // Wait for release

      done = true; // set exit flag
      break;
    }

    // -------------------------------------------------------------
    // 2. check PB1: clear screen and reset cursor back to pos 0
    // -------------------------------------------------------------
    if (IS_PB1_PRESSED())
    {
      wait_for_pb_pressed(PB1_IDX);
      lcd_clear();
      count = 0; // reset position
      wait_for_pb_released(PB1_IDX);
    }

    // -------------------------------------------------------------
    // 3. check keypad using NON-BLOCKING keypad_scan()
    // -------------------------------------------------------------
    key_val = keypad_scan(); // Non-blocking scan

    if (key_val != NO_KEY_PRESSED)
    {
      msec_delay(DELAY_DEBOUNCE);   // press debounce
      if (keypad_scan() == key_val) // re-verify key press
      {
        // screen full (32 chars), clear and wrap back to start
        if (count >= 32)
        {
          lcd_clear();
          count = 0;
        }

        // set address: 0~15 -> line 1, 16~31 -> line 2
        if (count < 16)
        {
          lcd_set_ddram_addr(LCD_LINE1_ADDR + count);
        }
        else
        {
          lcd_set_ddram_addr(LCD_LINE2_ADDR + (count - 16));
        }

        // print single hex char
        hex_to_lcd(key_val);

        count++; // next position

        // wait for keypad release & release debounce
        wait_no_key_pressed();
        msec_delay(DELAY_DEBOUNCE);
      }
    }
  }
}
void wait_for_pb_pressed(int8_t idx)
{
  while (!is_pb_down(idx))
  {
    msec_delay(DELAY_DEBOUNCE);
  }
}

void wait_for_pb_released(int8_t idx)
{

  while (!is_pb_up(idx))
  {
    msec_delay(DELAY_DEBOUNCE);
  }
}