/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab11p1_main.c
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 11 Part 1: UART menu and SPI interface to a 74HC595 shift
 *   register. The user enters an 8-bit value over UART, sends it over SPI,
 *   views the transmitted and received bytes on the LCD, and separately
 *   clocks the shift register's stored data to its parallel LED outputs.
 *
 * HARDWARE NOTES:
 *   SPI1 is connected to the 74HC595 serial data and shift-clock pins.
 *   The SPI1 CS0 pin is reassigned as a GPIO and used as the 74HC595 RCLK
 *   latch signal so that the parallel outputs change only when menu option 3
 *   is selected.
 *   The UART interface uses 115200 baud. The LED bar and seven-segment
 *   display on the expansion board remain disabled.
 ******************************************************************************/

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <ti/devices/msp/msp.h>

#include "LaunchPad.h"
#include "clock.h"
#include "lcd1602.h"
#include "spi.h"
#include "uart.h"

#define UART_BAUD_RATE          (115200)
#define SPI_DATA_MAX            (255)
#define SPI_INPUT_BUFFER_SIZE   (16)

void run_lab11_part1(void);
static void configure_shift_register_latch(void);
static void pulse_shift_register_latch(void);
static char read_selection(bool *ignore_line_feed);
static bool read_line(char *buffer, size_t buffer_size,
                      bool *ignore_line_feed);
static bool string_to_uint16(const char *string, uint16_t *value);
static void uint16_to_string(uint16_t value, char *buffer);
static void uart_write_string(const char *string);
static void uart_write_uint16(uint16_t value);
static void display_menu(void);
static void get_spi_data(bool *ignore_line_feed, uint8_t *spi_data);
static uint8_t transfer_spi_data(uint8_t spi_data);
static void display_spi_data(uint8_t sent, uint8_t received);

/*
 * @brief Initialize the board peripherals and start the Lab 11 application.
 *
 * Initializes the clock, board GPIO, expansion-board displays, LCD, UART,
 * and SPI. It also configures the 74HC595 latch pin and shows the startup
 * message before entering the interactive menu.
 *
 * @return None. The application remains active after the menu exits.
 */
int main(void)
{
  /* Set the system clock and configure the LaunchPad GPIO infrastructure. */
  clock_init_40mhz();
  launchpad_gpio_init();

  /* Initialize the expansion-board displays, then keep them turned off. */
  leds_init();
  seg7_init();
  leds_off();
  leds_disable();
  seg7_off();

  /* Initialize the LCD, UART terminal, and SPI peripheral. */
  I2C_mstr_init();
  lcd1602_init();
  UART_init(UART_BAUD_RATE);

  spi1_init();
  /* Use SPI1 CS0 as the manually controlled 74HC595 latch signal. */
  configure_shift_register_latch();

  /* Show startup status locally; the interactive menu is shown in UART. */
  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string("Program Running");
  lcd_set_ddram_addr(LCD_LINE2_ADDR);
  lcd_write_string("See serial port");

  run_lab11_part1();

  /* Keep the application alive if the menu function ever returns. */
  while (1)
  {
  }
}

/*
 * @brief Run the UART menu until the user selects the exit option.
 *
 * The selected SPI byte is kept between menu iterations. Option 1 changes
 * that byte, option 2 transfers it and displays both SPI bytes on the LCD,
 * and option 3 separately latches the shift register's data to the LEDs.
 * The seven-segment display and LED bar remain disabled throughout.
 *
 * @return None. The function returns after option 4 is selected.
 */
void run_lab11_part1(void)
{
  bool ignore_line_feed = false;
  bool running = true;
  uint8_t spi_data = 0U;
  char selection;

  while (running)
  {
    /* Show a fresh prompt for every menu operation. */
    display_menu();
    selection = read_selection(&ignore_line_feed);

    switch (selection)
    {
      case '1':
        get_spi_data(&ignore_line_feed, &spi_data);
        break;

      case '2':
      {
        /* SPI receives one byte at the same time it transmits one byte. */
        uint8_t received = transfer_spi_data(spi_data);
        display_spi_data(spi_data, received);
        uart_write_string("SPI transfer complete. LCD updated.\r\n\r\n");
        break;
      }

      case '3':
        /* Transfer and LED update are separate so the user controls latching. */
        pulse_shift_register_latch();
        uart_write_string("Shift register outputs updated.\r\n\r\n");
        break;

      case '4':
        uart_write_string("Thank you for using the program\r\n");
        running = false;
        /* Leave the board's expansion-board LEDs and seven-segment display off. */
        leds_off();
        leds_disable();
        seg7_off();
        /* Replace the startup/transfer display with the required exit message. */
        lcd_clear();
        lcd_set_ddram_addr(LCD_LINE1_ADDR);
        lcd_write_string("Program Stopped");
        break;

      default:
        uart_write_string("Invalid selection. Please enter 1-4.\r\n\r\n");
        break;
    }
  }
}

/*
 * @brief Configure SPI1 CS0's pin as the 74HC595 RCLK GPIO output.
 *
 * The lab circuit uses this pin for the storage-register clock, not as an
 * automatic SPI chip-select. It is initialized low so SPI transfers do not
 * update the 74HC595 parallel outputs before menu option 3.
 *
 * @return None.
 */
static void configure_shift_register_latch(void)
{
  /* Set the output low before switching the pin to GPIO mode. */
  GPIOB->DOUT31_0 &= ~LP_SPI_CS0_MASK;
  GPIOB->DOE31_0 |= LP_SPI_CS0_MASK;
  IOMUX->SECCFG.PINCM[LP_SPI_CS0_IOMUX] =
      IOMUX_PINCM_PC_CONNECTED | PINCM_GPIO_PIN_FUNC;
}

/*
 * @brief Generate a rising edge on the 74HC595 RCLK latch input.
 *
 * The rising edge copies the byte in the shift register to the parallel
 * outputs, updating the external LEDs. Call this only when the user requests
 * an LED update.
 *
 * @return None.
 */
static void pulse_shift_register_latch(void)
{
  /* A low-to-high transition on RCLK transfers the shifted byte to outputs. */
  GPIOB->DOUT31_0 |= LP_SPI_CS0_MASK;
  GPIOB->DOUT31_0 &= ~LP_SPI_CS0_MASK;
}

/*
 * @brief Read and echo one menu selection from a line of UART input.
 *
 * Only a line containing exactly one printable character is accepted. A
 * blank line or a line with multiple printable characters returns '\0',
 * which the menu treats as an invalid selection. CRLF terminal line endings
 * are handled by remembering to skip an LF that follows a CR.
 *
 * @param[in,out] ignore_line_feed Set when a CR was consumed; an immediately
 *                                 following LF is skipped and the flag cleared.
 * @return The sole character on the line, or '\0' for an empty/multi-character
 *         line.
 */
static char read_selection(bool *ignore_line_feed)
{
  char character;
  char selection = '\0';
  bool has_character = false;
  bool invalid = false;

  for (;;)
  {
    character = UART_in_char();

    if (*ignore_line_feed)
    {
      *ignore_line_feed = false;
      /* CRLF is one logical line ending, not two separate empty lines. */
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
      /* Reject empty and multi-character lines instead of guessing intent. */
      return ((has_character && !invalid) ? selection : '\0');
    }

    if ((character >= ' ') && (character <= '~'))
    {
      UART_out_char(character);
      if (!has_character)
      {
        selection = character;
        has_character = true;
      }
      else
      {
        /* Continue consuming the line, but do not accept extra characters. */
        invalid = true;
      }
    }
  }
}

/*
 * @brief Read and echo a complete line of printable UART input.
 *
 * Characters are stored up to buffer_size - 1 so that the line can be
 * null-terminated. Additional characters are still consumed and echoed, but
 * are discarded; the return value then indicates that the input did not fit.
 * CRLF is treated as a single line ending using ignore_line_feed.
 *
 * @param[out] buffer Destination for the input text and its terminating '\0'.
 * @param[in] buffer_size Size of buffer in bytes; must be at least 1.
 * @param[in,out] ignore_line_feed Set when a CR was consumed; an immediately
 *                                 following LF is skipped and the flag cleared.
 * @return true if the entire line fit in buffer; false if characters overflowed.
 */
static bool read_line(char *buffer, size_t buffer_size,
                      bool *ignore_line_feed)
{
  size_t length = 0U;
  bool overflow = false;
  char character;

  for (;;)
  {
    character = UART_in_char();

    if (*ignore_line_feed)
    {
      *ignore_line_feed = false;
      /* Discard the LF half of a CRLF terminator. */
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
      /* Leave buffer as a valid C string for the conversion routine. */
      buffer[length] = '\0';
      return !overflow;
    }

    if ((character >= ' ') && (character <= '~'))
    {
      UART_out_char(character);
      if (length < (buffer_size - 1U))
      {
        buffer[length] = character;
        length++;
      }
      else
      {
        /* Keep draining the input line so the next prompt starts cleanly. */
        overflow = true;
      }
    }
  }
}

/*
 * @brief Convert a decimal string to an unsigned integer in the SPI data range.
 *
 * The conversion is performed without standard-library parsing functions.
 * Empty strings, non-decimal characters, arithmetic overflow, and values
 * greater than SPI_DATA_MAX are rejected.
 *
 * @param[in] string Null-terminated decimal input.
 * @param[out] value Receives the converted value only when conversion succeeds.
 * @return true when string represents a value from 0 through SPI_DATA_MAX;
 *         otherwise false.
 */
static bool string_to_uint16(const char *string, uint16_t *value)
{
  uint16_t result = 0U;
  bool has_digit = false;

  while (*string != '\0')
  {
    uint16_t digit;

    if ((*string < '0') || (*string > '9'))
    {
      return false;
    }

    /* Convert the current ASCII digit to its numeric value. */
    digit = (uint16_t)(*string - '0');
    /* Check arithmetic capacity before multiplying the accumulated value. */
    if (result > (uint16_t)((UINT16_MAX - digit) / 10U))
    {
      return false;
    }
    result = (uint16_t)((result * 10U) + digit);
    /* The application sends one byte, so values above 255 are invalid. */
    if (result > SPI_DATA_MAX)
    {
      return false;
    }

    has_digit = true;
    string++;
  }

  if (!has_digit)
  {
    return false;
  }

  *value = result;
  return true;
}

/*
 * @brief Convert a uint16_t value to a null-terminated decimal string.
 *
 * Digits are extracted from least significant to most significant into a
 * temporary array, then copied to the output in reverse order. No standard
 * library formatting function is used.
 *
 * @param[in] value Unsigned integer to convert.
 * @param[out] buffer Destination for decimal digits and the terminating '\0'.
 *                    It must have room for at least 6 bytes.
 * @return None.
 */
static void uint16_to_string(uint16_t value, char *buffer)
{
  char reversed[5];
  size_t length = 0U;
  size_t index;

  do
  {
    /* Repeated division yields the decimal digits in reverse order. */
    reversed[length] = (char)('0' + (value % 10U));
    length++;
    value = (uint16_t)(value / 10U);
  }
  while (value != 0U);

  for (index = 0U; index < length; index++)
  {
    /* Copy the collected digits back from most significant to least. */
    buffer[index] = reversed[length - index - 1U];
  }
  buffer[length] = '\0';
}

/*
 * @brief Send a null-terminated string through UART.
 *
 * Each character is transmitted using the blocking UART output routine.
 *
 * @param[in] string Null-terminated string to transmit.
 * @return None.
 */
static void uart_write_string(const char *string)
{
  while (*string != '\0')
  {
    UART_out_char(*string);
    string++;
  }
}

/*
 * @brief Convert and transmit an unsigned integer as decimal text over UART.
 *
 * @param[in] value Integer to print.
 * @return None.
 */
static void uart_write_uint16(uint16_t value)
{
  char buffer[6];

  /* A uint16_t needs at most five decimal digits plus the null terminator. */
  uint16_to_string(value, buffer);
  uart_write_string(buffer);
}

/*
 * @brief Print the four available operations and the UART input prompt.
 *
 * The prompt intentionally has no newline so the user's echoed selection
 * appears on the same line.
 *
 * @return None.
 */
static void display_menu(void)
{
  uart_write_string("MENU OPTIONS\r\n");
  uart_write_string("  1. Set Data to Send\r\n");
  uart_write_string("  2. Send Data\r\n");
  uart_write_string("  3. Update LEDs\r\n");
  uart_write_string("  4. End Program\r\n");
  uart_write_string("Enter your selection: ");
}

/*
 * @brief Prompt for and store the byte to be sent over SPI.
 *
 * The input line is read into a bounded buffer and converted to an integer.
 * Invalid, empty, oversized, or out-of-range input resets spi_data to zero,
 * as required by the lab specification.
 *
 * @param[in,out] ignore_line_feed UART CRLF state shared with menu input.
 * @param[out] spi_data Receives the validated 0-255 value, or zero on error.
 * @return None.
 */
static void get_spi_data(bool *ignore_line_feed, uint8_t *spi_data)
{
  char input[SPI_INPUT_BUFFER_SIZE];
  uint16_t value;
  bool line_fits;

  uart_write_string("Set SPI Xmit data menu selected\r\n");
  uart_write_string("Enter a valid decimal number (0 to 255): ");
  line_fits = read_line(input, sizeof(input), ignore_line_feed);

  /* Accept the input only if it fit and parsed as a valid byte value. */
  if (line_fits && string_to_uint16(input, &value))
  {
    *spi_data = (uint8_t)value;
    uart_write_string("SPI Data set to: ");
    uart_write_uint16(value);
    uart_write_string("\r\n\r\n");
  }
  else
  {
    *spi_data = 0U;
    uart_write_string("ERROR: Invalid data entered.\r\n");
    uart_write_string("SPI data set to 0.\r\n\r\n");
  }
}

/*
 * @brief Transfer one byte over SPI1 and return the simultaneously received byte.
 *
 * SPI is full duplex: writing spi_data also clocks one byte into the receive
 * FIFO. The received byte is read before waiting for the peripheral to report
 * that the transfer and bus activity are fully complete.
 *
 * @param[in] spi_data Byte to transmit to the 74HC595.
 * @return Byte received on SPI1 MISO during the transfer.
 */
static uint8_t transfer_spi_data(uint8_t spi_data)
{
  uint8_t received;

  spi1_write_data(spi_data);
  received = spi1_read_data();
  /* Ensure all clocks have finished before the caller updates the LCD. */
  while (!spi1_xfer_done())
  {
  }

  return received;
}

/*
 * @brief Display the transmitted and received SPI byte values on the LCD.
 *
 * The LCD is cleared so old digits cannot remain after displaying a shorter
 * value. Decimal strings are written on separate lines using the lab's
 * required SENT and RCVD labels.
 *
 * @param[in] sent Byte transmitted to the shift register.
 * @param[in] received Byte simultaneously received from the shift register.
 * @return None.
 */
static void display_spi_data(uint8_t sent, uint8_t received)
{
  char buffer[6];

  /* Display the transmitted byte on LCD line 1. */
  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string(" SENT = ");
  uint16_to_string(sent, buffer);
  lcd_write_string(buffer);

  /* Display the received byte on LCD line 2. */
  lcd_set_ddram_addr(LCD_LINE2_ADDR);
  lcd_write_string("RCVD = ");
  uint16_to_string(received, buffer);
  lcd_write_string(buffer);
}
