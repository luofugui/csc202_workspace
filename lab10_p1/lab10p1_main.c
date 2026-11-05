/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab10_main.c
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 10 Part 1: Receive a name over UART and display it on the LCD.
 ******************************************************************************/

#include <stdint.h>

#include "LaunchPad.h"
#include "clock.h"
#include "lcd1602.h"
#include "uart.h"

#define UART_BAUD_RATE (115200U)
#define NAME_PREFIX    "Name: "
#define NAME_MAX_LENGTH \
  (CHARACTERS_PER_LCD_LINE - (sizeof(NAME_PREFIX) - 1U))

void run_lab10_part1(void);

int main(void)
{
  clock_init_40mhz();
  launchpad_gpio_init();

  lp_leds_init();
  lp_leds_deinit();
  leds_init();
  leds_disable();
  seg7_init();
  seg7_off();
  seg7_deinit();

  I2C_mstr_init();
  lcd1602_init();
  UART_init(UART_BAUD_RATE);

  run_lab10_part1();

  for (;;)
  {
  }
}

void run_lab10_part1(void)
{
  char    name[NAME_MAX_LENGTH + 1U];
  uint8_t name_length = 0U;
  char    character;

  lcd_clear();

  for (;;)
  {
    character = UART_in_char();

    if (character == '\r')
    {
      name[name_length] = '\0';
      UART_out_char('\r');
      UART_out_char('\n');
      break;
    }

    if ((character == '\b') || (character == 0x7f))
    {
      if (name_length > 0U)
      {
        name_length--;
        name[name_length] = '\0';
        UART_out_char('\b');
        UART_out_char(' ');
        UART_out_char('\b');
      }
      continue;
    }

    if ((character >= ' ') && (character <= '~'))
    {
      if (name_length < NAME_MAX_LENGTH)
      {
        name[name_length] = character;
        name_length++;
        UART_out_char(character);
      }
      else
      {
        UART_out_char('\a');
      }
    }
  }

  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string(NAME_PREFIX);
  lcd_write_string(name);
  lcd_set_ddram_addr(LCD_LINE2_ADDR);
  lcd_write_string("Program Stopped");
}
