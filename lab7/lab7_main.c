/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab7_main.c
 * CREATE DATE:    2026-10-13   
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 7: LCD message scrolling and SOS Morse-code display.
 *
 *   - Part 1: Scroll a short message on LCD line 2; PB1 ends the part.
 *   - Part 2: Scroll a longer message within LCD line 2; PB1 ends the part.
 *   - PB2 starts Part 2 after the transition prompt.
 *   - SysTick continues the SOS pattern on seven-segment digit 0.
 *
 * HARDWARE INTERACTIONS:
 *   - HD44780 LCD1602 over I2C.
 *   - Expansion-board PB1 ends the current scroll; PB2 starts Part 2.
 *   - Seven-segment digit 0 displays the SOS Morse pattern.
 *
 * TIMING CONSIDERATIONS:
 *   - SysTick period: approximately 10.25 ms.
 *   - LCD scroll interval: 200 ms; button polling/debounce interval: 10 ms.
 ******************************************************************************/

#include <stdbool.h>
#include <stdint.h>

#include "LaunchPad.h"
#include "clock.h"
#include "lcd1602.h"
#include <ti/devices/msp/msp.h>

//-----------------------------------------------------------------------------
// Symbolic Constants
//-----------------------------------------------------------------------------

// Delays
#define DELAY_DEBOUNCE (10)
#define DELAY_200MS (200)

#define MSPMO_CLOCK_FREQUENCY      (40E6)
#define SYST_TICK_PERIOD           (10.25E-3)
#define SYST_TICK_PERIOD_COUNT     ((uint32_t)(SYST_TICK_PERIOD * MSPMO_CLOCK_FREQUENCY))
#define NUM_STATES                 (18)
//-----------------------------------------------------------------------------
// Function Prototypes
//-----------------------------------------------------------------------------

void run_lab7_part1(void);
void run_lab7_part2(void);
void wait_for_pb2_to_start_part2(void);
bool is_pb_pressed_debounced(uint8_t idx);
void wait_for_scroll_interval(bool *done);
void lcd_write_string_window(const char *string, uint8_t start_lcd_addr,
                             uint8_t max_lcd_addr);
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
  dipsw_init();
  lcd_clear();
  leds_init();
  leds_disable();
  seg7_init();

    // Start with the LED bar and seven-segment display off.
  leds_off();
  leds_disable();
  seg7_off();

    // Run both parts while SysTick continues the SOS pattern.
  run_lab7_part1();
  wait_for_pb2_to_start_part2();
  run_lab7_part2();

    // Stop the SOS pattern after Part 2 completes.
  sys_tick_disable();
  seg7_off();

  while (1)
  {
  }
}

/*******************************************************************************
 * SOS MORSE-CODE DATA
 ******************************************************************************/


// SOS 
const uint8_t seg7_letter_code[] =
{
  0x6D, 0x00, 0x6D, 0x00, 0x6D, 0x00, // S
  0x3F, 0x00, 0x3F, 0x00, 0x3F, 0x00, // O
  0x6D, 0x00, 0x6D, 0x00, 0x6D, 0x00  // S
};

const uint8_t delay_count[] =
{
  0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x18, // dots
  0x24, 0x24, 0x24, 0x24, 0x24, 0x24, // dashes
  0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x30  // dots
};

/**
 * @brief  SysTick Interrupt Service Routine for refreshing SOS Morse code.
 * @param  None
 * @return None
 */
void SysTick_Handler(void)
{
  static uint16_t delay_time = 1;
  static uint16_t code_index = 0;

    delay_time--;
 
  if (delay_time == 0)
  {
    seg7_on(seg7_letter_code[code_index], SEG7_DIG0_ENABLE_IDX);
    delay_time = delay_count[code_index];
    code_index++;

    if (code_index == NUM_STATES)
    {
      code_index = 0;
    }
  }
}

/**
 * @brief  Executes Lab 7 Part 1: SOS on 7-seg and scrolling message on LCD.
 * @param  None
 * @return None
 */
void run_lab7_part1(void)
{
  char msg[] = "Microcontrollers are fun.";
  bool done = false;
  int16_t start_addr;
  int16_t offset;
  int16_t len = 0;

  while (msg[len] != '\0')
  {
    len++;
  }

  // 1. Initialize LCD and SysTick
  lcd_clear();
  leds_disable();
  sys_tick_init(SYST_TICK_PERIOD_COUNT);

  while (!done)
  {
    // Move the message onto line 2 from the right edge.
    for (start_addr = 0x4F; (start_addr >= 0x40) && (!done); start_addr--)
    {
      if (is_pb_pressed_debounced(PB1_IDX))
      {
        done = true;
      }
      else
      {
        lcd_clear();
        lcd_write_string_window(msg, (uint8_t)start_addr, 0x4F);
        wait_for_scroll_interval(&done);
      }
    }

    // Continue until the final character has moved off the left edge.
    offset = 1;
    while ((offset <= len) && (!done))
    {
      if (is_pb_pressed_debounced(PB1_IDX))
      {
        done = true;
      }
      else
      {
        lcd_clear();
        lcd_write_string_window(msg + offset, LCD_LINE2_ADDR, 0x4F);
        wait_for_scroll_interval(&done);
        offset++;
      }
    }
  }

  // 4. Handle PB1 exit condition
  if (done)
  {
    lcd_clear();
    lcd_set_ddram_addr(LCD_LINE1_ADDR);
    lcd_write_string("Part 1 Done");
    wait_for_pb_released(PB1_IDX);
  }
}

void wait_for_pb2_to_start_part2(void)
{
  lcd_set_ddram_addr(LCD_LINE2_ADDR);
  lcd_write_string("Press PB2");
  wait_for_pb_pressed(PB2_IDX);
  wait_for_pb_released(PB2_IDX);

  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string("Running Part 2");
  msec_delay(1000);
}

bool is_pb_pressed_debounced(uint8_t idx)
{
  bool pressed = is_pb_down(idx);

  if (pressed)
  {
    msec_delay(DELAY_DEBOUNCE);
    pressed = is_pb_down(idx);
  }

  return pressed;
}

void wait_for_scroll_interval(bool *done)
{
  uint16_t elapsed = 0;

  while ((elapsed < DELAY_200MS) && (!*done))
  {
    msec_delay(DELAY_DEBOUNCE);
    elapsed += DELAY_DEBOUNCE;

    if (is_pb_pressed_debounced(PB1_IDX))
    {
      *done = true;
    }
  }
}

void lcd_write_string_window(const char *string, uint8_t start_lcd_addr,
                             uint8_t max_lcd_addr)
{
  uint8_t line2_end_addr = LCD_LINE2_ADDR + CHARACTERS_PER_LCD_LINE - 1;
  uint16_t current_lcd_addr = start_lcd_addr;

  if ((start_lcd_addr < LCD_LINE2_ADDR) ||
      (start_lcd_addr > line2_end_addr) ||
      (max_lcd_addr < start_lcd_addr))
  {
    return;
  }

  if (max_lcd_addr > line2_end_addr)
  {
    max_lcd_addr = line2_end_addr;
  }

  lcd_set_ddram_addr(start_lcd_addr);
  while ((*string != '\0') && (current_lcd_addr <= max_lcd_addr))
  {
    lcd_write_char((uint8_t)*string++);
    current_lcd_addr++;
  }
}

void run_lab7_part2(void)
{
  char msg[] = "Microcontrollers are fun. I love programming in MSPM0+ assembly code!!!";
  bool done = false;
  int16_t start_addr;
  int16_t offset;
  int16_t len = 0;

  while (msg[len] != '\0')
  {
    len++;
  }

  lcd_clear();
  leds_disable();
  sys_tick_init(SYST_TICK_PERIOD_COUNT);

  while (!done)
  {
    for (start_addr = 0x4F; (start_addr >= 0x40) && (!done); start_addr--)
    {
      if (is_pb_pressed_debounced(PB1_IDX))
      {
        done = true;
      }
      else
      {
        lcd_clear();
        lcd_write_string_window(msg, (uint8_t)start_addr, 0x4F);
        wait_for_scroll_interval(&done);
      }
    }

    offset = 1;
    while ((offset <= len) && (!done))
    {
      if (is_pb_pressed_debounced(PB1_IDX))
      {
        done = true;
      }
      else
      {
        lcd_clear();
        lcd_write_string_window(msg + offset, LCD_LINE2_ADDR, 0x4F);
        wait_for_scroll_interval(&done);
        offset++;
      }
    }
  }

  if (done)
  {
    lcd_clear();
    lcd_set_ddram_addr(LCD_LINE1_ADDR);
    lcd_write_string("Part 2 Done");
    wait_for_pb_released(PB1_IDX);
  }
}

void wait_for_pb_pressed(int8_t idx)
{
  bool pressed = false;

  while (!pressed)
  {
    while (!is_pb_down(idx))
    {
      msec_delay(DELAY_DEBOUNCE);
    }

    msec_delay(DELAY_DEBOUNCE);
    pressed = is_pb_down(idx);
  }
}

void wait_for_pb_released(int8_t idx)
{

  while (!is_pb_up(idx))
  {
    msec_delay(DELAY_DEBOUNCE);
  }
}