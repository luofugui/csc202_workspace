/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab10p2_main.c
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 10 Part 2: UART menu for the counter, temperature, and LEDs.
 ******************************************************************************/

#include <stdbool.h>
#include <stdint.h>

#include <ti/devices/msp/msp.h>

#include "LaunchPad.h"
#include "adc.h"
#include "clock.h"
#include "lcd1602.h"
#include "uart.h"

#define UART_BAUD_RATE             (115200U)
#define TEMPERATURE_ADC_CHANNEL    (5U)
#define LED_FLASH_COUNT            (3U)
#define LED_FLASH_DELAY_MS         (250U)
#define SEG7_DIGIT_ZERO             (0U)

void run_lab10_part2(void);
static char read_selection(bool *ignore_line_feed);
static void uart_write_string(const char *string);
static void display_menu(void);
static void flash_leds(void);
static void update_seg7(bool increment);
static void display_temp(void);

int main(void)
{
  /* Initialize the board peripherals and ADC used by the menu options. */
  clock_init_40mhz();
  launchpad_gpio_init();
  leds_init();
  leds_off();
  leds_disable();
  seg7_init();

  I2C_mstr_init();
  lcd1602_init();
  UART_init(UART_BAUD_RATE);
  ADC0_init(ADC12_MEMCTL_VRSEL_VDDA_VSSA);

  run_lab10_part2();

  while(1)
  {
  }
}

/*
 * Run the UART menu and dispatch each valid selection to its corresponding
 * counter, temperature, LED, or shutdown operation.
 */
void run_lab10_part2(void)
{
  bool ignore_line_feed = false;
  char selection;

  lcd_clear();
  update_seg7(false);

  for (;;)
  {
    display_menu();
    selection = read_selection(&ignore_line_feed);

    switch (selection)
    {
      case '1':
        update_seg7(true);
        uart_write_string("Counter incremented.\r\n\r\n");
        break;

      case '2':
        display_temp();
        uart_write_string("Temperature updated on the LCD.\r\n\r\n");
        break;

      case '3':
        seg7_off();
        flash_leds();
        update_seg7(false);
        uart_write_string("LEDs flashed three times.\r\n\r\n");
        break;

      case '4':
        uart_write_string("Thank you for using the program\r\n");
        leds_off();
        leds_disable();
        seg7_off();
        seg7_deinit();
        leds_deinit();
        lcd_clear();
        lcd_set_ddram_addr(LCD_LINE1_ADDR);
        lcd_write_string("Program Stopped");
        return;

      default:
        uart_write_string("Invalid selection. Please enter 1-4.\r\n\r\n");
        break;
    }
  }
}

/*
 * Read and echo one menu selection from a line of UART input.
 * The line-feed flag skips the LF that may follow a CR from the terminal.
 * Returns the single printable selection, or '\0' for an empty or invalid line.
 */
static char read_selection(bool *ignore_line_feed)
{
  char    character;
  char    selection = '\0';
  bool    has_character = false;
  bool    invalid = false;

  for (;;)
  {
    character = UART_in_char();

    if (*ignore_line_feed != false)
    {
      *ignore_line_feed = false;
      if (character == '\n')
      {
        continue;
      }
    }

    if ((character == '\r') || (character == '\n'))
    {
      UART_out_char('\r');
      UART_out_char('\n');
      *ignore_line_feed = (character == '\r');
      if ((has_character != false) && (invalid == false))
      {
        return selection;
      }
      return '\0';
    }

    if ((character >= ' ') && (character <= '~'))
    {
      UART_out_char(character);
      if (has_character == false)
      {
        selection = character;
        has_character = true;
      }
      else
      {
        invalid = true;
      }
    }
  }
}

/*
 * Send a null-terminated string through UART.
 * string points to the first character to transmit.
 */
static void uart_write_string(const char *string)
{
  while (*string != '\0')
  {
    UART_out_char(*string);
    string++;
  }
}

/* Display the available menu choices and prompt for input. */
static void display_menu(void)
{
  uart_write_string("MENU OPTIONS\r\n");
  uart_write_string("  1. Increment count on 7-segment display\r\n");
  uart_write_string("  2. Show current temperature\r\n");
  uart_write_string("  3. Flash LEDs 3 times\r\n");
  uart_write_string("  4. End Program\r\n");
  uart_write_string("Enter your selection: ");
}

/* Flash all LEDs the configured number of times, then disable them. */
static void flash_leds(void)
{
  uint8_t flash;

  leds_enable();
  for (flash = 0U; flash < LED_FLASH_COUNT; flash++)
  {
    leds_on(0xFFU);
    msec_delay(LED_FLASH_DELAY_MS);
    leds_off();
    msec_delay(LED_FLASH_DELAY_MS);
  }
  leds_disable();
}

/*
 * Update and display the counter on the selected seven-segment digit.
 * Increment the counter when increment is true; otherwise display its value.
 */
static void update_seg7(bool increment)
{
  static uint8_t count = 0U;

  if (increment != false)
  {
    count = (uint8_t)((count + 1U) % 10U);
  }

  seg7_hex(count, SEG7_DIGIT_ZERO);
}

/* Read the thermistor and display the rounded temperature in Fahrenheit. */
static void display_temp(void)
{
  uint32_t temperature_adc_value;
  float    temperature_celsius;
  float    temperature_fahrenheit;
  uint16_t temperature_fahrenheit_rounded;

  temperature_adc_value = ADC0_in(TEMPERATURE_ADC_CHANNEL);
  temperature_celsius =
      thermistor_calc_temperature((int)temperature_adc_value);
  temperature_fahrenheit = (temperature_celsius * 9.0F / 5.0F) + 32.0F;
  temperature_fahrenheit_rounded =
      (uint16_t)(temperature_fahrenheit + 0.5F);

  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string("Temperature:");
  lcd_set_ddram_addr(LCD_LINE2_ADDR);
  lcd_write_string("Temp = ");
  lcd_write_doublebyte(temperature_fahrenheit_rounded);
  lcd_write_char(0xDFU);
  lcd_write_char('F');
}
