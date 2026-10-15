/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab7_p4_main.c
 * CREATE DATE:    2026-10-13
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 7 Part 4: GPIO interrupts and LCD counter.
 *
 *   - PB1 stops the counter through a GPIO interrupt.
 *   - PB2 toggles a message on the second LCD line through a GPIO interrupt.
 *   - The counter is displayed on the LCD and as a binary value on the LEDs.
 ******************************************************************************/

#include <stdint.h>

#include "LaunchPad.h"
#include "clock.h"
#include "lcd1602.h"
#include <ti/devices/msp/msp.h>

//-----------------------------------------------------------------------------
// Symbolic Constants
//-----------------------------------------------------------------------------

#define PB1_INTERRUPT_MASK         DIP_SW3_MASK
#define PB2_INTERRUPT_MASK         DIP_SW4_MASK
#define COUNTER_MAX                (99U)
#define COUNTER_DELAY_MS           (200U)
#define COUNTER_LCD_COLUMN         (7U)

//-----------------------------------------------------------------------------
// Interrupt Flags
//-----------------------------------------------------------------------------

static volatile bool pb1_stop_flag = false;
static volatile bool pb2_toggle_flag = false;

//-----------------------------------------------------------------------------
// Function Prototypes
//-----------------------------------------------------------------------------

void run_lab7_part4(void);
static void config_pb1_interrupts(void);
static void config_pb2_interrupts(void);

// Main
//-----------------------------------------------------------------------------

int main(void)
{
  clock_init_40mhz();
  launchpad_gpio_init();
  I2C_mstr_init();
  lcd1602_init();
  dipsw_init();
  leds_init();
  seg7_init();

  run_lab7_part4();

  while (1)
  {
  }
}

/**
 * @brief Configures the expansion-board PB1 GPIO interrupt on GPIOB DIO18.
 */
static void config_pb1_interrupts(void)
{
  GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
  GPIOB->POLARITY31_16 =
      (GPIOB->POLARITY31_16 & ~GPIO_POLARITY31_16_DIO18_MASK) |
      GPIO_POLARITY31_16_DIO18_RISE;
  GPIOB->CPU_INT.IMASK |= PB1_INTERRUPT_MASK;
  NVIC_EnableIRQ(GPIOB_INT_IRQn);
}

/**
 * @brief Configures the expansion-board PB2 GPIO interrupt on GPIOA DIO15.
 */
static void config_pb2_interrupts(void)
{
  GPIOA->CPU_INT.ICLR = PB2_INTERRUPT_MASK;
  GPIOA->POLARITY15_0 =
      (GPIOA->POLARITY15_0 & ~GPIO_POLARITY15_0_DIO15_MASK) |
      GPIO_POLARITY15_0_DIO15_RISE;
  GPIOA->CPU_INT.IMASK |= PB2_INTERRUPT_MASK;
  NVIC_EnableIRQ(GPIOA_INT_IRQn);
}

/**
 * @brief Handles the shared GPIOA/GPIOB interrupt group.
 */
void GROUP1_IRQHandler(void)
{
  uint32_t group_iidx = CPUSS->INT_GROUP[1].IIDX;

  if (group_iidx == CPUSS_INT_GROUP_IIDX_STAT_INT0)
  {
    if ((GPIOA->CPU_INT.MIS & PB2_INTERRUPT_MASK) != 0U)
    {
      pb2_toggle_flag = !pb2_toggle_flag;
      GPIOA->CPU_INT.ICLR = PB2_INTERRUPT_MASK;
    }
  }
  else if (group_iidx == CPUSS_INT_GROUP_IIDX_STAT_INT1)
  {
    if ((GPIOB->CPU_INT.MIS & PB1_INTERRUPT_MASK) != 0U)
    {
      pb1_stop_flag = true;
      GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
    }
  }
  else
  {
  }
}

/**
 * @brief Runs the LCD and LED counter until PB1 is pressed.
 */
void run_lab7_part4(void)
{
  uint8_t counter = 0U;
  bool pb2_message_visible = false;

  lcd_clear();
  leds_off();
  leds_enable();
  seg7_off();

  config_pb1_interrupts();
  config_pb2_interrupts();
  __enable_irq();

  while (pb1_stop_flag == false)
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

    leds_on(counter);

    if (pb2_toggle_flag != pb2_message_visible)
    {
      pb2_message_visible = pb2_toggle_flag;
      lcd_set_ddram_addr(LCD_LINE2_ADDR);
      if (pb2_message_visible != false)
      {
        lcd_write_string("PB2 PRESSED");
      }
      else
      {
        lcd_write_string("           ");
      }
    }

    msec_delay(COUNTER_DELAY_MS);
    if (counter == COUNTER_MAX)
    {
      counter = 0U;
    }
    else
    {
      counter++;
    }
  }

  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string("Program Stopped");
}
