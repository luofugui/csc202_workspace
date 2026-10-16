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

#define PB1_INTERRUPT_MASK DIP_SW3_MASK
#define PB2_INTERRUPT_MASK DIP_SW4_MASK
#define COUNTER_MAX (99U)
#define COUNTER_DELAY_MS (200U)
#define DELAY_DEBOUNCE (10U)
#define COUNTER_LCD_COLUMN (6U)

//-----------------------------------------------------------------------------
// Interrupt Flags
//-----------------------------------------------------------------------------

static volatile bool pb1_stop_flag     = false;
static volatile bool pb2_press_pending = false;

//-----------------------------------------------------------------------------
// Function Prototypes
//-----------------------------------------------------------------------------

void        run_lab7_part4(void);
static void config_pb1_interrupts(void);
static void config_pb2_interrupts(void);

// Main
//-----------------------------------------------------------------------------

/**
 * @brief Sets up the clock and board peripherals, runs the Part 4 counter,
 *        then parks the CPU once the counter has been stopped.
 */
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

  leds_off();
  NVIC_DisableIRQ(GPIOA_INT_IRQn);

  while (1)
  {
  }
}

/**
 * @brief Configures the expansion-board PB1 GPIO interrupt on GPIOB DIO18.
 *
 * Clears any stale flag first, then triggers on the rising edge and enables
 * the interrupt in both the GPIO block and the NVIC.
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
 *
 * Same idea as PB1, just on GPIOA: clear the old flag, pick the rising edge,
 * then turn the interrupt on.
 */
static void config_pb2_interrupts(void)
{
  GPIOA->CPU_INT.ICLR = PB2_INTERRUPT_MASK;
  GPIOA->POLARITY15_0 = (GPIOA->POLARITY15_0 & ~GPIO_POLARITY15_0_DIO15_MASK) |
                        GPIO_POLARITY15_0_DIO15_RISE;
  GPIOA->CPU_INT.IMASK |= PB2_INTERRUPT_MASK;
  NVIC_EnableIRQ(GPIOA_INT_IRQn);
}

/**
 * @brief Handles the shared GPIOA/GPIOB interrupt group.
 *
 * GPIOA and GPIOB share one handler, so we loop on the group index until
 * nothing is pending. Each case only sets a flag and clears its interrupt;
 * the real work is left to the main loop to keep the ISR short.
 */
void GROUP1_IRQHandler(void)
{
  uint32_t group_iidx;
  uint32_t gpio_mis;

  do
  {
    group_iidx = CPUSS->INT_GROUP[1].IIDX;

    switch (group_iidx)
    {
      case CPUSS_INT_GROUP_IIDX_STAT_INT0:
        gpio_mis = GPIOA->CPU_INT.MIS;
        if ((gpio_mis & PB2_INTERRUPT_MASK) == PB2_INTERRUPT_MASK)
        {
          pb2_press_pending   = true;
          GPIOA->CPU_INT.ICLR = PB2_INTERRUPT_MASK;
        }
        break;

      case CPUSS_INT_GROUP_IIDX_STAT_INT1:
        gpio_mis = GPIOB->CPU_INT.MIS;
        if ((gpio_mis & PB1_INTERRUPT_MASK) == PB1_INTERRUPT_MASK)
        {
          pb1_stop_flag       = true;
          GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
        }
        break;

      default:
        break;
    }
  } while (group_iidx != CPUSS_INT_GROUP_IIDX_STAT_NO_INTR);
}

/**
 * @brief Runs the LCD and LED counter until PB1 is pressed.
 *
 * Counts 0-99 and shows the value on the LCD and LEDs. The 200 ms delay is
 * split into small steps so a PB1/PB2 press gets noticed quickly. PB2 toggles
 * a message on line 2. When PB1 stops the loop, "Program Stopped" is shown.
 */
void run_lab7_part4(void)
{
  uint8_t  counter             = 0U;
  bool     pb2_message_visible = false;
  uint16_t delay_elapsed_ms;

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
    lcd_write_byte(counter);

    leds_on(counter);

    for (delay_elapsed_ms = 0U;
         (delay_elapsed_ms < COUNTER_DELAY_MS) && (pb1_stop_flag == false);
         delay_elapsed_ms += DELAY_DEBOUNCE)
    {
      if (pb2_press_pending != false)
      {
        GPIOA->CPU_INT.IMASK &= ~PB2_INTERRUPT_MASK;
        GPIOA->CPU_INT.ICLR = PB2_INTERRUPT_MASK;
        pb2_press_pending   = false;

        if (pb1_stop_flag == false)
        {
          pb2_message_visible = !pb2_message_visible;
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

        GPIOA->CPU_INT.ICLR = PB2_INTERRUPT_MASK;
        if (pb1_stop_flag == false)
        {
          GPIOA->CPU_INT.IMASK |= PB2_INTERRUPT_MASK;
        }
      }

      msec_delay(DELAY_DEBOUNCE);
    }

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
