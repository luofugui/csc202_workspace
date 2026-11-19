/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab12p1_main.c
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 12 Part 1: a TIMA0 interrupt updates a seven-segment countdown
 *   while the main thread scrolls a message across the LCD.
 ******************************************************************************/

#include <stdbool.h>
#include <stdint.h>

#include <ti/devices/msp/msp.h>

#include "LaunchPad.h"
#include "clock.h"
#include "lcd1602.h"

#define TIMER_TICK_HZ          (1000000U)
#define TIMER_TICK_PERIOD_MS   (1U)
#define COUNTDOWN_START        (9U)
#define COUNTDOWN_PERIOD_MS    (3000U)
#define LCD_SCROLL_DELAY_MS    (200U)
#define LCD_LINE_LENGTH        (16U)

static volatile uint8_t countdown = COUNTDOWN_START;
static volatile uint16_t millisecond_count = 0U;
static volatile bool countdown_finished = false;

void run_lab12_part1(void);
static void configure_countdown_timer(void);
static void stop_countdown_timer(void);
static void scroll_lcd_message(void);

int main(void)
{
  clock_init_40mhz();
  launchpad_gpio_init();

  run_lab12_part1();

  while (true)
  {
  }
}

/*
 * Run the timer-controlled countdown and scroll the required LCD message
 * until the timer ISR signals that the countdown has reached zero.
 */
void run_lab12_part1(void)
{
  I2C_mstr_init();
  lcd1602_init();

  leds_init();
  seg7_init();
  leds_off();
  leds_disable();

  countdown = COUNTDOWN_START;
  millisecond_count = 0U;
  countdown_finished = false;
  seg7_hex(countdown, SEG7_DIG3_ENABLE_IDX);

  lcd_clear();
  configure_countdown_timer();

  while (!countdown_finished)
  {
    scroll_lcd_message();
  }

  stop_countdown_timer();

  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string("Program Stopped");
}

/*
 * Configure TIMA0 for a 1 MHz up-counter that generates a zero event every
 * millisecond. The timer signal remains internal; no timer I/O pin is used.
 */
static void configure_countdown_timer(void)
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
      ((get_bus_clock_freq() / TIMER_TICK_HZ) - 1U);

  TIMA0->COUNTERREGS.LOAD =
      GPTIMER_LOAD_LD_MASK & ((TIMER_TICK_HZ / 1000U) - 1U);
  TIMA0->COUNTERREGS.CTRCTL = (GPTIMER_CTRCTL_CVAE_ZEROVAL |
                               GPTIMER_CTRCTL_CM_UP |
                               GPTIMER_CTRCTL_REPEAT_REPEAT_1);
  TIMA0->COMMONREGS.CCLKCTL = GPTIMER_CCLKCTL_CLKEN_ENABLED;
  TIMA0->CPU_INT.IMASK = GPTIMER_CPU_INT_IMASK_Z_SET;

  NVIC_ClearPendingIRQ(TIMA0_INT_IRQn);
  NVIC_EnableIRQ(TIMA0_INT_IRQn);
  TIMA0->COUNTERREGS.CTRCTL |= GPTIMER_CTRCTL_EN_ENABLED;
}

/*
 * Stop TIMA0 and disable both its peripheral and NVIC interrupt sources.
 */
static void stop_countdown_timer(void)
{
  TIMA0->COUNTERREGS.CTRCTL &= ~GPTIMER_CTRCTL_EN_MASK;
  TIMA0->CPU_INT.IMASK = GPTIMER_CPU_INT_IMASK_Z_CLR;
  TIMA0->COMMONREGS.CCLKCTL = GPTIMER_CCLKCTL_CLKEN_DISABLED;
  NVIC_DisableIRQ(TIMA0_INT_IRQn);
  NVIC_ClearPendingIRQ(TIMA0_INT_IRQn);
}

/*
 * Redraw a 16-character window of "Programming is fun" on LCD line 1.
 */
static void scroll_lcd_message(void)
{
  static const char message[] = "Programming is fun";
  static const uint16_t message_length = sizeof(message) - 1U;
  static uint16_t scroll_offset = 0U;
  char line[LCD_LINE_LENGTH + 1U];
  uint16_t column;

  for (column = 0U; column < LCD_LINE_LENGTH; column++)
  {
    uint16_t message_index = scroll_offset + column;
    line[column] = (message_index < message_length) ?
                       message[message_index] :
                       ' ';
  }
  line[LCD_LINE_LENGTH] = '\0';

  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string(line);
  msec_delay(LCD_SCROLL_DELAY_MS);

  scroll_offset++;
  if (scroll_offset >= (message_length + LCD_LINE_LENGTH))
  {
    scroll_offset = 0U;
  }
}

void TIMA0_IRQHandler(void)
{
  uint32_t interrupt_index = TIMA0->CPU_INT.IIDX;

  if ((interrupt_index == GPTIMER_CPU_INT_IIDX_STAT_Z) &&
      !countdown_finished)
  {
    millisecond_count++;
    if (millisecond_count >= (COUNTDOWN_PERIOD_MS / TIMER_TICK_PERIOD_MS))
    {
      millisecond_count = 0U;
      if (countdown > 0U)
      {
        countdown--;
        seg7_hex(countdown, SEG7_DIG3_ENABLE_IDX);
        countdown_finished = (countdown == 0U);
      }
    }
  }
}
