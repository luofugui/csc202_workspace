/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab8p2_main.c
 * CREATE DATE:    2026-10-22
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 8 Part 2: Read a potentiometer with the ADC and display the
 *   conversion value on the LCD while indicating its range on the LED bar.
 *   PB1 stops the program through a GPIO interrupt.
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
#define POTENTIOMETER_ADC_CHANNEL (7U)
#define ADC_MAX_VALUE (4095U)
#define ADC_SAMPLE_DELAY_MS (100U)

//-----------------------------------------------------------------------------
// Interrupt Flags
//-----------------------------------------------------------------------------

static volatile bool pb1_stop_flag = false;

//-----------------------------------------------------------------------------
// Function Prototypes
//-----------------------------------------------------------------------------

void run_lab8_part2(void);
void config_pb1_interrupt(void);

//-----------------------------------------------------------------------------
// Main
//-----------------------------------------------------------------------------

int main(void)
{
  clock_init_40mhz();
  launchpad_gpio_init();
  I2C_mstr_init();
  // if (lcd1602_init() != I2C_SUCCESS)
  // {
  //   lp_leds_init();
  //   lp_leds_on(LP_RED_LED1_IDX);
  //   while (1)
  //   {
  //   }
  // }
  lcd1602_init();
  dipsw_init();
  ADC0_init(ADC12_MEMCTL_VRSEL_VDDA_VSSA);
  leds_init();
  seg7_init();

  run_lab8_part2();

  while (1)
  {
  }
}

/**
 * @brief Reads ADC channel 7 and updates the LCD and LED bar until PB1 is pressed.
 */
void run_lab8_part2(void)
{
  uint32_t adc_value;
  uint8_t led_count;
  uint8_t led_idx;

  lcd_clear();
  leds_off();
  leds_enable();
  seg7_off();

  config_pb1_interrupt();
  __enable_irq();

  while (pb1_stop_flag == false)
  {
    adc_value = ADC0_in(POTENTIOMETER_ADC_CHANNEL);
    led_count = (uint8_t)((adc_value * (MAX_NUM_LEDS + 1U)) /
                          (ADC_MAX_VALUE + 1U));

    leds_off();
    for (led_idx = 0U; led_idx < led_count; led_idx++)
    {
      led_on(led_idx);
    }

    lcd_set_ddram_addr(LCD_LINE1_ADDR);
    lcd_write_string("ADC = ");
    lcd_write_doublebyte((uint16_t)adc_value);

    lcd_set_ddram_addr(LCD_LINE2_ADDR);
    lcd_write_string("LED = ");
    lcd_write_doublebyte(led_count);

    msec_delay(ADC_SAMPLE_DELAY_MS);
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

/**
 * @brief Enables a rising-edge interrupt for the expansion-board PB1 input.
 */
void config_pb1_interrupt(void)
{
  GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
  GPIOB->POLARITY31_16 =
      (GPIOB->POLARITY31_16 & ~GPIO_POLARITY31_16_DIO18_MASK) |
      GPIO_POLARITY31_16_DIO18_RISE;
  GPIOB->CPU_INT.IMASK |= PB1_INTERRUPT_MASK;
  NVIC_EnableIRQ(GPIOB_INT_IRQn);
}

/**
 * @brief Sets the stop flag when the expansion-board PB1 interrupt occurs.
 */
void GROUP1_IRQHandler(void)
{
  uint32_t group_iidx;

  do
  {
    group_iidx = CPUSS->INT_GROUP[1].IIDX;

    if (group_iidx == CPUSS_INT_GROUP_IIDX_STAT_INT1)
    {
      if ((GPIOB->CPU_INT.MIS & PB1_INTERRUPT_MASK) == PB1_INTERRUPT_MASK)
      {
        pb1_stop_flag = true;
        GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
      }
    }
  } while (group_iidx != CPUSS_INT_GROUP_IIDX_STAT_NO_INTR);
}
