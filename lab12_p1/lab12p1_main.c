/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab12p1_main.c
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 12 Part 1: TIMA0 generates 1 ms interrupts to update a
 *   seven-segment countdown every three seconds while the main thread scrolls
 *   "Programming is fun" across the LCD. The application stops the timer and
 *   displays "Program Stopped" when the countdown reaches zero.
 *
 * HARDWARE NOTES:
 *   TIMA0 is used as an internal timer and does not drive an I/O pin.
 *   The countdown is displayed on DIG3 of the expansion-board seven-segment
 *   display. The LCD shows the scrolling message on its first line.
 ******************************************************************************/

#include <stdbool.h>
#include <stdint.h>

#include <ti/devices/msp/msp.h>

#include "LaunchPad.h"
#include "clock.h"
#include "lcd1602.h"

#define TIMER_TICK_HZ          (1000000)
#define TIMER_TICK_PERIOD_MS   (1)
#define COUNTDOWN_START        (9)
#define COUNTDOWN_PERIOD_MS    (3000)
#define LCD_SCROLL_DELAY_MS    (200)
#define LCD_LINE_LENGTH        (16)

static volatile uint8_t countdown = COUNTDOWN_START;
static volatile uint16_t millisecond_count = 0U;
static volatile bool countdown_finished = false;

void run_lab12_part1(void);
static void configure_countdown_timer(void);
static void stop_countdown_timer(void);
static void scroll_lcd_message(void);

/*
 * @brief Initialize the board and run the Lab 12 Part 1 application.
 *
 * Initializes the system clock and LaunchPad GPIO, then starts the countdown
 * and LCD scrolling application.
 *
 * @return None. The application remains active after the countdown completes.
 */
int main(void)
{
  /* Set the system clock and configure the LaunchPad GPIO infrastructure. */
  clock_init_40mhz();
  launchpad_gpio_init();

  run_lab12_part1();

  /* Keep the application alive if the main application function returns. */
  while (true)
  {
  }
}

/*
 * @brief Run the timer-controlled countdown and scroll the LCD message.
 *
 * Initializes the LCD and expansion-board displays, then scrolls
 * "Programming is fun" while the TIMA0 interrupt independently counts time.
 * When the countdown reaches zero, the timer is stopped and the LCD displays
 * the program-stopped message.
 *
 * @return None.
 */
void run_lab12_part1(void)
{
  /* Initialize the LCD and expansion-board display hardware. */
  I2C_mstr_init();
  lcd1602_init();

  leds_init();
  seg7_init();
  leds_off();
  leds_disable();

  /* Reset the countdown state and show its initial value on DIG3. */
  countdown = COUNTDOWN_START;
  millisecond_count = 0U;
  countdown_finished = false;
  seg7_hex(countdown, SEG7_DIG3_ENABLE_IDX);

  /* Start with a cleared LCD, then enable the periodic timer interrupt. */
  lcd_clear();
  configure_countdown_timer();

  /* Keep the main thread available for LCD updates while the ISR counts. */
  while (!countdown_finished)
  {
    scroll_lcd_message();
  }

  /* Stop timing and display the required completion message. */
  stop_countdown_timer();

  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string("Program Stopped");
}

/*
 * @brief Configure TIMA0 to generate a 1 ms zero event.
 *
 * Selects the 1 MHz timer clock, loads 999 for a period of 1000 timer ticks,
 * enables zero-event interrupts, and starts the counter. The timer signal is
 * internal and does not use a pin.
 *
 * @return None.
 */
static void configure_countdown_timer(void)
{
  /* Reset and enable the timer peripheral before configuring its registers. */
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

  /* 999 plus the starting count gives 1000 ticks, or 1 ms at 1 MHz. */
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
 * @brief Stop TIMA0 and disable its interrupt sources.
 *
 * Disables the counter, timer interrupt, timer clock, and NVIC interrupt,
 * then clears any pending NVIC request.
 *
 * @return None.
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
 * @brief Display the next 16-character window of the scrolling message.
 *
 * Characters beyond the end of the message are replaced with spaces. The
 * offset advances after each display interval and wraps after the message has
 * moved fully across the LCD.
 *
 * @return None.
 */
static void scroll_lcd_message(void)
{
  static const char message[] = "Programming is fun";
  static const uint16_t message_length = sizeof(message) - 1U;
  static uint16_t scroll_offset = 0U;
  char line[LCD_LINE_LENGTH + 1U];
  uint16_t column;

  /* Build a complete LCD row from the current message offset. */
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

  /* Advance one character, then wrap after the message and trailing spaces. */
  scroll_offset++;
  if (scroll_offset >= (message_length + LCD_LINE_LENGTH))
  {
    scroll_offset = 0U;
  }
}

/*
 * @brief Handle TIMA0 zero events and update the countdown.
 *
 * Accumulates 1 ms timer events until three seconds have elapsed, decrements
 * the displayed digit, and marks the countdown complete at zero.
 *
 * @return None.
 */
void TIMA0_IRQHandler(void)
{
  uint32_t interrupt_index = TIMA0->CPU_INT.IIDX;

  /* Ignore unrelated timer interrupts and do not update after completion. */
  if ((interrupt_index == GPTIMER_CPU_INT_IIDX_STAT_Z) &&
      !countdown_finished)
  {
    millisecond_count++;
    /* Convert the 1 ms event count into one update every three seconds. */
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
