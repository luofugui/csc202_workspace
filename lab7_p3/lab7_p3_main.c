/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab7_main.c
 * CREATE DATE:    2026-10-13
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 7 Part 3: DIP-switch monitoring and LCD counter.
 *
 *   - SysTick counts the DIP switches that are ON and displays the count
 *     on seven-segment digit 0.
 *   - The main task counts from 0 through 99 on the LCD line 1.
 *
 * HARDWARE INTERACTIONS:
 *   - HD44780 LCD1602 over I2C.
 *   - Expansion-board DIP switches are read by the SysTick ISR.
 *   - Seven-segment digit 0 displays the number of switches that are ON.
 *
 * TIMING CONSIDERATIONS:
 *   - SysTick period: 10.24 ms.
 *   - The LCD counter updates every 200 ms.
 ******************************************************************************/

#include <stdint.h>

#include "LaunchPad.h"
#include "clock.h"
#include "lcd1602.h"
#include <ti/devices/msp/msp.h>

//-----------------------------------------------------------------------------
// Symbolic Constants
//-----------------------------------------------------------------------------

#define MSPMO_CLOCK_FREQUENCY (40E6)
#define SYST_TICK_PERIOD (10.24E-3)
#define SYST_TICK_PERIOD_COUNT                                                 \
  ((uint32_t)(SYST_TICK_PERIOD * MSPMO_CLOCK_FREQUENCY))
#define NUM_DIP_SWITCHES (4U)
#define COUNTER_MAX (99U)
#define COUNTER_DELAY_MS (200U)
#define COUNTER_LCD_COLUMN (7U)
//-----------------------------------------------------------------------------
// Function Prototypes
//-----------------------------------------------------------------------------

void run_lab7_part3(void);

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
  leds_init();
  seg7_init();

  lcd_clear();
  leds_off();
  leds_disable();
  seg7_off();

  sys_tick_init(SYST_TICK_PERIOD_COUNT);
  run_lab7_part3();

  sys_tick_disable();
  seg7_off();

  while (1)
  {
  }
}

void SysTick_Handler(void)
{
  uint8_t dip_switches = dipsw_read();
  uint8_t on_count     = 0;
  uint8_t switch_mask  = 0x01;

  for (uint8_t switch_idx = 0; switch_idx < NUM_DIP_SWITCHES; switch_idx++)
  {
    if ((dip_switches & switch_mask) != 0U)
    {
      on_count++;
    }

    switch_mask <<= 1;
  }

  seg7_hex(on_count, SEG7_DIG0_ENABLE_IDX);
}

/**
 * @brief Runs the LCD counter while SysTick scans the DIP switches.
 * @param  None
 * @return None
 */
void run_lab7_part3(void)
{
  uint8_t counter = 0;

  while (1)
  {
    lcd_set_ddram_addr((uint8_t)(LCD_LINE1_ADDR + COUNTER_LCD_COLUMN));

    if (counter >= 10U)
    {
      lcd_write_char((uint8_t)('0' + (counter / 10U)));
      lcd_write_char((uint8_t)('0' + (counter % 10U)));
    }
    else
    {
      lcd_write_char(' ');
      lcd_write_char((uint8_t)('0' + counter));
    }

    msec_delay(COUNTER_DELAY_MS);
    if (counter == COUNTER_MAX)
    {
      counter = 0;
    }
    else
    {
      counter++;
    }
  }
}
