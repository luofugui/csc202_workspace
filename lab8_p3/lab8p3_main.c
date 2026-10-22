/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab8p3_main.c
 * CREATE DATE:    2026-10-22
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 8 Part 3: Read the potentiometer continuously and update the
 *   temperature display when PB2 is pressed. PB1 stops the program.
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
#define POTENTIOMETER_ADC_CHANNEL (7U)
#define TEMPERATURE_ADC_CHANNEL (5U)
#define ADC_MAX_VALUE (4095U)
#define ADC_SAMPLE_DELAY_MS (100U)

//-----------------------------------------------------------------------------
// Interrupt Flags and Data
//-----------------------------------------------------------------------------

static volatile bool     pb1_stop_flag             = false;
static volatile bool     pb2_temperature_pending   = false;
static volatile uint32_t pb2_temperature_adc_value = 0U;

//-----------------------------------------------------------------------------
// Function Prototypes
//-----------------------------------------------------------------------------

void run_lab8_part3(void);
void config_pb1_interrupt(void);
void config_pb2_interrupt(void);

//-----------------------------------------------------------------------------
// Main
//-----------------------------------------------------------------------------

int main(void)
{
  clock_init_40mhz();
  launchpad_gpio_init();
  I2C_mstr_init();
  lcd1602_init();
  dipsw_init();
  ADC0_init(ADC12_MEMCTL_VRSEL_VDDA_VSSA);
  leds_init();
  seg7_init();

  run_lab8_part3();
  return 0;
}

/**
 * @brief Reads the potentiometer continuously and updates temperature on PB2.
 */
void run_lab8_part3(void)
{
  uint32_t adc_value;
  uint32_t temperature_adc_value;
  uint8_t  led_count;
  uint8_t  led_idx;
  bool     temperature_update_pending;
  float    temperature_celsius;
  float    temperature_fahrenheit;
  uint16_t temperature_fahrenheit_rounded;

  lcd_clear();
  leds_off();
  leds_enable();
  seg7_off();

  config_pb1_interrupt();
  config_pb2_interrupt();
  __enable_irq();

  while (pb1_stop_flag == false)
  {
    __disable_irq();
    adc_value = ADC0_in(POTENTIOMETER_ADC_CHANNEL);
    __enable_irq();

    led_count =
        (uint8_t)((adc_value * (MAX_NUM_LEDS + 1U)) / (ADC_MAX_VALUE + 1U));

    leds_off();
    for (led_idx = 0U; led_idx < led_count; led_idx++)
    {
      led_on(led_idx);
    }

    lcd_set_ddram_addr(LCD_LINE1_ADDR);
    lcd_write_string("ADC = ");
    lcd_write_doublebyte((uint16_t)adc_value);

    __disable_irq();
    temperature_update_pending = pb2_temperature_pending;
    if (temperature_update_pending != false)
    {
      temperature_adc_value   = pb2_temperature_adc_value;
      pb2_temperature_pending = false;
    }
    __enable_irq();

    if (temperature_update_pending != false)
    {
      temperature_celsius =
          thermistor_calc_temperature((int)temperature_adc_value);
      temperature_fahrenheit = (temperature_celsius * 9.0F / 5.0F) + 32.0F;
      temperature_fahrenheit_rounded =
          (uint16_t)(temperature_fahrenheit + 0.5F);

      lcd_set_ddram_addr(LCD_LINE2_ADDR);
      lcd_write_string("Temp = ");
      lcd_write_doublebyte(temperature_fahrenheit_rounded);
      lcd_write_char(0xDFU);
      lcd_write_char('F');
    }

    msec_delay(ADC_SAMPLE_DELAY_MS);
  }

  // Disable interrupts and clear interrupt flags for PB1 and PB2 before cleanup
  __disable_irq();
  // Clear interrupt flags for PB1 and PB2
  GPIOA->CPU_INT.IMASK &= ~PB2_INTERRUPT_MASK;
  GPIOA->CPU_INT.ICLR = PB2_INTERRUPT_MASK;
  GPIOB->CPU_INT.IMASK &= ~PB1_INTERRUPT_MASK;
  GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
  // Clear any pending interrupt flags for PB1 and PB2
  NVIC_DisableIRQ(GPIOA_INT_IRQn);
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
  // Configure PB1 interrupt for rising edge
  GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
  // Set PB1 polarity to rising edge
  GPIOB->POLARITY31_16 =
      (GPIOB->POLARITY31_16 & ~GPIO_POLARITY31_16_DIO18_MASK) |
      GPIO_POLARITY31_16_DIO18_RISE;
  GPIOB->CPU_INT.IMASK |= PB1_INTERRUPT_MASK;
  NVIC_EnableIRQ(GPIOB_INT_IRQn);
}

/**
 * @brief Enables a rising-edge interrupt for the expansion-board PB2 input.
 */
void config_pb2_interrupt(void)
{
  // Configure PB2 interrupt for rising edge
  GPIOA->CPU_INT.ICLR = PB2_INTERRUPT_MASK;
  // Set PB2 polarity to rising edge
  GPIOA->POLARITY15_0 = (GPIOA->POLARITY15_0 & ~GPIO_POLARITY15_0_DIO15_MASK) |
                        GPIO_POLARITY15_0_DIO15_RISE;
  GPIOA->CPU_INT.IMASK |= PB2_INTERRUPT_MASK;
  NVIC_EnableIRQ(GPIOA_INT_IRQn);
}

/**
 * @brief Reads the temperature ADC channel for PB2 and sets the stop flag for
 * PB1.
 */
void GROUP1_IRQHandler(void)
{
  uint32_t group_iidx;

  do
  {
    // Read the interrupt index for group 1
    group_iidx = CPUSS->INT_GROUP[1].IIDX;

    switch (group_iidx)
    {
      // Handle PB2 interrupt (temperature sensor)
      case CPUSS_INT_GROUP_IIDX_STAT_INT0:
        if ((GPIOA->CPU_INT.MIS & PB2_INTERRUPT_MASK) == PB2_INTERRUPT_MASK)
        {
          GPIOA->CPU_INT.ICLR       = PB2_INTERRUPT_MASK;
          pb2_temperature_adc_value = ADC0_in(TEMPERATURE_ADC_CHANNEL);
          pb2_temperature_pending   = true;
        }
        break;
      // Handle PB1 interrupt (stop button)
      case CPUSS_INT_GROUP_IIDX_STAT_INT1:
        if ((GPIOB->CPU_INT.MIS & PB1_INTERRUPT_MASK) == PB1_INTERRUPT_MASK)
        {
          pb1_stop_flag       = true;
          GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
        }
        break;
      // Handle no interrupt case (default)
      default:
        break;
    }
    // Continue looping until no more interrupts are pending
  } while (group_iidx != CPUSS_INT_GROUP_IIDX_STAT_NO_INTR);
}