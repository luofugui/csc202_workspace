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
#include "adc.h"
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
#define ADC_TREASHOLD 2000
#define PHOTOSENSOR_ADC0_CHANNEL (7U)

//-----------------------------------------------------------------------------
// Interrupt Flags potentiometer
//-----------------------------------------------------------------------------

static volatile bool pb1_stop_flag     = false;
static volatile bool pb2_press_pending = false;

//-----------------------------------------------------------------------------
// Function Prototypes
//-----------------------------------------------------------------------------

void        run_lab8_part1(void);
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
  OPA0_init(PHOTOSENSOR_ADC0_CHANNEL);
  OPA0_enable();
  ADC0_init(ADC12_MEMCTL_VRSEL_INTREF_VSSA);
  config_pb1_interrupts();
  config_pb2_interrupts();

  run_lab8_part1();
  leds_off();
  NVIC_DisableIRQ(GPIOA_INT_IRQn);

  while (1)
  {
  }
}
void run_lab8_part1(void)
{
  bool        done      = false;
  uint16_t    adc_value = 0;
  const char *dark_msg  = "Status: Dark   ";
  const char *light_msg = "Status: Light ";
  while (!done)
  {
    lcd_set_ddram_addr(LCD_LINE1_ADDR);

    // read ADC0
    adc_value = ADC0_in(PHOTOSENSOR_ADC0_CHANNEL);
    if (adc_value < ADC_TREASHOLD)
    {
      lcd_write_string(dark_msg);
    }
    else
    {
      lcd_write_string(light_msg);
    }

    lcd_set_ddram_addr(LCD_LINE2_ADDR);
    lcd_write_doublebyte(adc_value);

    if (pb1_stop_flag == true)
    {
     done = true;
    }
    msec_delay(COUNTER_DELAY_MS);
  }
   __disable_irq();
      GPIOB->CPU_INT.IMASK &= ~PB1_INTERRUPT_MASK;
      GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
      NVIC_DisableIRQ(GPIOB_INT_IRQn);

      leds_disable();
      leds_off();
      seg7_off();
      dipsw_deinit();
      seg7_deinit();
      leds_deinit();

      lcd_clear();
      lcd_set_ddram_addr(LCD_LINE1_ADDR);
      lcd_write_string("Program Stopped");
}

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