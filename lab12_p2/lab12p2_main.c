/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab12p2_main.c
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 12 Part 2: measure distance with the HC-SR04 using TIMA0 input
 *   capture, display the result on the LCD, and signal nearby objects with LEDs.
 ******************************************************************************/

#include <stdbool.h>
#include <stdint.h>

#include <ti/devices/msp/msp.h>

#include "LaunchPad.h"
#include "clock.h"
#include "lcd1602.h"

#define TIMER_CLOCK_HZ             (1000000U)
#define ECHO_TIMEOUT_MS            (40U)
#define MEASUREMENT_INTERVAL_MS    (500U)
#define TRIGGER_PULSE_US            (10U)
#define ALARM_DISTANCE_MM          (150U)
#define MAX_DISTANCE_MM           (4000U)
#define LCD_LINE_LENGTH              (16U)
#define PB1_INTERRUPT_MASK         (DIP_SW3_MASK)
#define ECHO_INTERRUPT_MASK        (GPTIMER_CPU_INT_IMASK_CCD2_SET | \
                                    GPTIMER_CPU_INT_IMASK_CCU2_SET)

static volatile bool stop_requested = false;
static volatile bool echo_waiting_for_fall = false;
static volatile bool echo_ready = false;
static volatile uint32_t echo_start_count = 0U;
static volatile uint32_t echo_pulse_width = 0U;

void run_lab12_part2(void);
static void configure_trigger_pin(void);
static void configure_echo_timer(void);
static void configure_pb1_interrupt(void);
static void set_capture_edge(uint32_t edge);
static bool capture_echo_pulse(uint32_t *pulse_width);
static void update_distance_display(uint32_t distance_mm);
static void update_distance_status(const char *status);
static void update_alarm_leds(bool alarm_active);
static void stop_peripherals(void);
static void wait_measurement_interval(void);

int main(void)
{
  clock_init_40mhz();
  launchpad_gpio_init();

  run_lab12_part2();

  while (true)
  {
  }
}

void run_lab12_part2(void)
{
  uint32_t pulse_width;
  uint32_t distance_mm;

  I2C_mstr_init();
  lcd1602_init();
  leds_init();
  seg7_init();
  dipsw_init();
  dipsw_filter_enable();

  leds_off();
  leds_disable();
  seg7_off();

  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string("Distance Reading");
  lcd_set_ddram_addr(LCD_LINE2_ADDR);
  lcd_write_string("Dist: waiting   ");

  configure_trigger_pin();
  configure_echo_timer();
  configure_pb1_interrupt();
  __enable_irq();

  while (!stop_requested)
  {
    if (capture_echo_pulse(&pulse_width))
    {
      distance_mm = (pulse_width * 343U) / 2000U;

      if (distance_mm <= MAX_DISTANCE_MM)
      {
        update_distance_display(distance_mm);
        update_alarm_leds(distance_mm <= ALARM_DISTANCE_MM);
      }
      else
      {
        update_distance_status("Out of range    ");
        update_alarm_leds(false);
      }
    }
    else if (!stop_requested)
    {
      update_distance_status("Dist: No echo   ");
      update_alarm_leds(false);
    }

    wait_measurement_interval();
  }

  stop_peripherals();

  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string("Program Stopped");
}

/*
 * Use the LED0 pad as the HC-SR04 trigger output. It is the board's TIMA0
 * channel 3 pin, but is driven as GPIO to generate the required 10 us pulse.
 */
static void configure_trigger_pin(void)
{
  IOMUX->SECCFG.PINCM[LED0_IOMUX] =
      IOMUX_PINCM_PC_CONNECTED | PINCM_GPIO_PIN_FUNC;
  GPIOA->DOUT31_0 &= ~LED0_MASK;
  GPIOA->DOE31_0 |= LED0_MASK;
}

/*
 * Configure TIMA0 as a free-running 1 MHz up-counter and CCP2 as an input
 * capture channel. Capture edges are selected alternately by the ISR.
 */
static void configure_echo_timer(void)
{
  TIMA0->GPRCM.RSTCTL = (GPTIMER_RSTCTL_KEY_UNLOCK_W |
                         GPTIMER_RSTCTL_RESETSTKYCLR_CLR |
                         GPTIMER_RSTCTL_RESETASSERT_ASSERT);
  TIMA0->GPRCM.PWREN = (GPTIMER_PWREN_KEY_UNLOCK_W |
                        GPTIMER_PWREN_ENABLE_ENABLE);
  clock_delay(24U);

  TIMA0->CLKSEL = (GPTIMER_CLKSEL_BUSCLK_SEL_ENABLE |
                   GPTIMER_CLKSEL_MFCLK_SEL_DISABLE |
                   GPTIMER_CLKSEL_LFCLK_SEL_DISABLE);
  TIMA0->CLKDIV = GPTIMER_CLKDIV_RATIO_DIV_BY_1;
  TIMA0->COMMONREGS.CPS =
      GPTIMER_CPS_PCNT_MASK &
      ((get_bus_clock_freq() / TIMER_CLOCK_HZ) - 1U);
  TIMA0->COUNTERREGS.LOAD = GPTIMER_LOAD_LD_MASK;
  TIMA0->COUNTERREGS.CTRCTL = (GPTIMER_CTRCTL_CLC_CCCTL2_LCOND |
                               GPTIMER_CTRCTL_CAC_CCCTL2_ACOND |
                               GPTIMER_CTRCTL_CZC_CCCTL2_ZCOND |
                               GPTIMER_CTRCTL_CVAE_ZEROVAL |
                               GPTIMER_CTRCTL_CM_UP |
                               GPTIMER_CTRCTL_REPEAT_REPEAT_1);

  IOMUX->SECCFG.PINCM[LED2_IOMUX] =
      IOMUX_PINCM_PC_CONNECTED | IOMUX_PINCM48_PF_TIMA0_CCP2;
  GPIOB->DOE31_0 &= ~LED2_MASK;

  TIMA0->COMMONREGS.CCPD = (GPTIMER_CCPD_C0CCP0_INPUT |
                            GPTIMER_CCPD_C0CCP1_INPUT |
                            GPTIMER_CCPD_C0CCP2_INPUT |
                            GPTIMER_CCPD_C0CCP3_INPUT);
  TIMA0->COUNTERREGS.IFCTL_23[0] = GPTIMER_IFCTL_23_ISEL_CCPX_INPUT;
  set_capture_edge(GPTIMER_CCCTL_23_CCOND_CC_TRIG_RISE);

  TIMA0->COMMONREGS.CCLKCTL = GPTIMER_CCLKCTL_CLKEN_ENABLED;
  TIMA0->CPU_INT.IMASK = 0U;
  NVIC_ClearPendingIRQ(TIMA0_INT_IRQn);
  NVIC_EnableIRQ(TIMA0_INT_IRQn);
  TIMA0->COUNTERREGS.CTRCTL |= GPTIMER_CTRCTL_EN_ENABLED;
}

static void set_capture_edge(uint32_t edge)
{
  TIMA0->COUNTERREGS.CCCTL_23[0] =
      (GPTIMER_CCCTL_23_CCUPD_IMMEDIATELY |
       GPTIMER_CCCTL_23_COC_CAPTURE |
       GPTIMER_CCCTL_23_ZCOND_CC_TRIG_NO_EFFECT |
       GPTIMER_CCCTL_23_LCOND_CC_TRIG_NO_EFFECT |
       GPTIMER_CCCTL_23_ACOND_TIMCLK |
       edge);
}

static void configure_pb1_interrupt(void)
{
  GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
  GPIOB->POLARITY31_16 =
      (GPIOB->POLARITY31_16 & ~GPIO_POLARITY31_16_DIO18_MASK) |
      GPIO_POLARITY31_16_DIO18_RISE;
  GPIOB->CPU_INT.IMASK |= PB1_INTERRUPT_MASK;
  NVIC_ClearPendingIRQ(GPIOB_INT_IRQn);
  NVIC_EnableIRQ(GPIOB_INT_IRQn);
}

static bool capture_echo_pulse(uint32_t *pulse_width)
{
  uint32_t elapsed_ms = 0U;

  echo_ready = false;
  echo_waiting_for_fall = false;
  echo_pulse_width = 0U;
  set_capture_edge(GPTIMER_CCCTL_23_CCOND_CC_TRIG_RISE);
  TIMA0->CPU_INT.ICLR = (GPTIMER_CPU_INT_ICLR_CCD2_CLR |
                         GPTIMER_CPU_INT_ICLR_CCU2_CLR);
  TIMA0->CPU_INT.IMASK = ECHO_INTERRUPT_MASK;

  GPIOA->DOUT31_0 |= LED0_MASK;
  usec_delay(TRIGGER_PULSE_US);
  GPIOA->DOUT31_0 &= ~LED0_MASK;

  while (!echo_ready && !stop_requested &&
         (elapsed_ms < ECHO_TIMEOUT_MS))
  {
    msec_delay(1U);
    elapsed_ms++;
  }

  TIMA0->CPU_INT.IMASK = 0U;

  if (echo_ready && !stop_requested)
  {
    *pulse_width = echo_pulse_width;
    return true;
  }

  return false;
}

static void update_distance_display(uint32_t distance_mm)
{
  char digits[10];
  char line[LCD_LINE_LENGTH + 1U];
  uint8_t digit_count = 0U;
  uint8_t position = 0U;
  uint8_t index;
  uint32_t value = distance_mm;

  do
  {
    digits[digit_count] = (char)('0' + (value % 10U));
    digit_count++;
    value /= 10U;
  }
  while (value > 0U);

  line[position++] = 'D';
  line[position++] = 'i';
  line[position++] = 's';
  line[position++] = 't';
  line[position++] = ':';
  line[position++] = ' ';

  for (index = digit_count; index > 0U; index--)
  {
    line[position++] = digits[index - 1U];
  }

  line[position++] = ' ';
  line[position++] = 'm';
  line[position++] = 'm';
  while (position < LCD_LINE_LENGTH)
  {
    line[position++] = ' ';
  }
  line[LCD_LINE_LENGTH] = '\0';

  lcd_set_ddram_addr(LCD_LINE2_ADDR);
  lcd_write_string(line);
}

static void update_distance_status(const char *status)
{
  lcd_set_ddram_addr(LCD_LINE2_ADDR);
  lcd_write_string(status);
}

static void update_alarm_leds(bool alarm_active)
{
  if (alarm_active)
  {
    leds_off();
    leds_on(0xF0U);
    leds_enable();
  }
  else
  {
    leds_off();
    leds_disable();
  }
}

static void wait_measurement_interval(void)
{
  uint32_t delay_elapsed_ms;

  for (delay_elapsed_ms = 0U;
       (delay_elapsed_ms < MEASUREMENT_INTERVAL_MS) && !stop_requested;
       delay_elapsed_ms += 10U)
  {
    msec_delay(10U);
  }
}

static void stop_peripherals(void)
{
  __disable_irq();

  TIMA0->COUNTERREGS.CTRCTL &= ~GPTIMER_CTRCTL_EN_MASK;
  TIMA0->CPU_INT.IMASK = 0U;
  TIMA0->COMMONREGS.CCLKCTL = GPTIMER_CCLKCTL_CLKEN_DISABLED;
  NVIC_DisableIRQ(TIMA0_INT_IRQn);
  NVIC_ClearPendingIRQ(TIMA0_INT_IRQn);

  GPIOB->CPU_INT.IMASK &= ~PB1_INTERRUPT_MASK;
  GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
  NVIC_DisableIRQ(GPIOB_INT_IRQn);
  NVIC_ClearPendingIRQ(GPIOB_INT_IRQn);

  GPIOA->DOUT31_0 &= ~LED0_MASK;
  leds_off();
  leds_disable();
  seg7_off();
}

void TIMA0_IRQHandler(void)
{
  uint32_t interrupt_index = TIMA0->CPU_INT.IIDX;
  uint32_t captured_count;

  if ((interrupt_index == GPTIMER_CPU_INT_IIDX_STAT_CCD2) ||
      (interrupt_index == GPTIMER_CPU_INT_IIDX_STAT_CCU2))
  {
    captured_count = TIMA0->COUNTERREGS.CC_23[0];

    if (!echo_waiting_for_fall)
    {
      echo_start_count = captured_count;
      echo_waiting_for_fall = true;
      set_capture_edge(GPTIMER_CCCTL_23_CCOND_CC_TRIG_FALL);
    }
    else
    {
      echo_pulse_width = captured_count - echo_start_count;
      echo_waiting_for_fall = false;
      echo_ready = true;
      TIMA0->CPU_INT.IMASK = 0U;
    }
  }
}

void GROUP1_IRQHandler(void)
{
  uint32_t group_iidx;

  do
  {
    group_iidx = CPUSS->INT_GROUP[1].IIDX;

    if ((group_iidx == CPUSS_INT_GROUP_IIDX_STAT_INT1) &&
        ((GPIOB->CPU_INT.MIS & PB1_INTERRUPT_MASK) != 0U))
    {
      stop_requested = true;
      GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
    }
  }
  while (group_iidx != CPUSS_INT_GROUP_IIDX_STAT_NO_INTR);
}
