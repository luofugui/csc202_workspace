/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab12p2_main.c
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 12 Part 2: trigger an HC-SR04 measurement, capture its Echo
 *   pulse with TIMA0, calculate and display distance in millimeters, and light
 *   the upper four LEDs when an object is within the alarm threshold. Pressing
 *   SW3 stops the measurement loop and disables the peripherals.
 *
 * HARDWARE NOTES:
 *   TRIG uses the LED0 pad as GPIO output. ECHO uses the LED2 pad as the
 *   TIMA0_CCP2 input. Connect the sensor ground to board ground. The HC-SR04
 *   Echo output is typically 5 V; use a level shifter or voltage divider
 *   before connecting it to the MSP input.
 ******************************************************************************/

#include <stdbool.h>
#include <stdint.h>

#include <ti/devices/msp/msp.h>

#include "LaunchPad.h"
#include "clock.h"
#include "lcd1602.h"

#define TIMER_CLOCK_HZ             (1000000U)
#define TIMER_COUNTER_MASK         (0xFFFFU)
#define ECHO_TIMEOUT_MS            (40U)
#define MEASUREMENT_INTERVAL_MS    (500U)
#define TRIGGER_PULSE_US            (10U)
#define ALARM_DISTANCE_MM          (150U)
#define MAX_DISTANCE_MM           (500U)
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
static void configure_capture_edges(void);
static bool capture_echo_pulse(uint32_t *pulse_width);
static void update_distance_display(uint32_t distance_mm);
static void update_distance_status(const char *status);
static void update_alarm_leds(bool alarm_active);
static void stop_peripherals(void);
static void wait_measurement_interval(void);

/*
 * @brief Initialize the board and run the Lab 12 Part 2 application.
 *
 * Initializes the system clock and LaunchPad GPIO, then starts the sensor
 * measurement application.
 *
 * @return None. The application remains active after the measurement loop ends.
 */
int main(void)
{
  /* Set the system clock and configure the LaunchPad GPIO infrastructure. */
  clock_init_40mhz();
  launchpad_gpio_init();

  run_lab12_part2();

  /* Keep the application alive if the main application function returns. */
  while (true)
  {
  }
}

/*
 * @brief Run the HC-SR04 distance-measurement application.
 *
 * Initializes the LCD, expansion-board displays, sensor pins, and interrupts.
 * Repeatedly measures distance and updates the LCD and alarm LEDs until SW3
 * requests a stop, then disables the peripherals and displays the exit message.
 *
 * @return None.
 */
void run_lab12_part2(void)
{
  uint32_t pulse_width;
  uint32_t distance_mm;

  /* Initialize the LCD, LEDs, seven-segment display, and filtered switch. */
  I2C_mstr_init();
  lcd1602_init();
  leds_init();
  seg7_init();
  dipsw_init();
  dipsw_filter_enable();

  leds_off();
  leds_disable();
  seg7_off();

  /* Show the application title and waiting status before the first reading. */
  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string("Distance Reading");
  lcd_set_ddram_addr(LCD_LINE2_ADDR);
  lcd_write_string("Dist: waiting   ");

  configure_trigger_pin();
  configure_echo_timer();
  configure_pb1_interrupt();
  __enable_irq();

  /* Update distance on capture; report No echo if the measurement times out. */
  while (!stop_requested)
  {
    if (capture_echo_pulse(&pulse_width))
    {
      /* Convert the Echo round-trip time to one-way distance in millimeters. */
      distance_mm = (pulse_width * 343) / 2000;

      /* This display limit is separate from the sensor's rated range. */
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

  /* Disable the timer and interrupts before displaying the stopped message. */
  stop_peripherals();

  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string("Program Stopped");
}

/*
 * @brief Configure the LED0 pad as the HC-SR04 trigger output.
 *
 * The pad can be used as a TIMA0 channel pin, but is configured as GPIO here
 * so the application can generate the sensor's 10 us trigger pulse.
 *
 * @return None.
 */
static void configure_trigger_pin(void)
{
  /* Select GPIO function and initialize the trigger low before output mode. */
  IOMUX->SECCFG.PINCM[LED0_IOMUX] =
      IOMUX_PINCM_PC_CONNECTED | PINCM_GPIO_PIN_FUNC;
  GPIOA->DOUT31_0 &= ~LED0_MASK;
  GPIOA->DOE31_0 |= LED0_MASK;
}

/*
 * @brief Configure TIMA0 as a 1 MHz free-running input-capture timer.
 *
 * Routes the LED2 pad to CCP2, enables both-edge capture interrupts, and
 * starts the 16-bit up-counter used to measure the HC-SR04 Echo pulse.
 *
 * @return None.
 */
static void configure_echo_timer(void)
{
  /* Reset and power the timer before configuring its clock and input. */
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
  /* Use the full 16-bit range; the capture ISR accounts for counter wrap. */
  TIMA0->COUNTERREGS.LOAD = TIMER_COUNTER_MASK;
  TIMA0->COUNTERREGS.CTRCTL = (GPTIMER_CTRCTL_CLC_CCCTL2_LCOND |
                               GPTIMER_CTRCTL_CAC_CCCTL2_ACOND |  
                               GPTIMER_CTRCTL_CZC_CCCTL2_ZCOND |
                               GPTIMER_CTRCTL_CVAE_ZEROVAL |
                               GPTIMER_CTRCTL_CM_UP |
                               GPTIMER_CTRCTL_REPEAT_REPEAT_1);

  IOMUX->SECCFG.PINCM[LED2_IOMUX] =
      IOMUX_PINCM_INENA_ENABLE |
      IOMUX_PINCM_PC_CONNECTED |
      IOMUX_PINCM48_PF_TIMA0_CCP2;
  GPIOB->DOE31_0 &= ~LED2_MASK;

  /* Route CCP2 to its capture input, enable interrupts, and start TIMA0. */
  TIMA0->COMMONREGS.CCPD = (GPTIMER_CCPD_C0CCP0_INPUT |
                            GPTIMER_CCPD_C0CCP1_INPUT |
                            GPTIMER_CCPD_C0CCP2_INPUT |
                            GPTIMER_CCPD_C0CCP3_INPUT);
  TIMA0->COUNTERREGS.IFCTL_23[0] = GPTIMER_IFCTL_23_ISEL_CCPX_INPUT;
  configure_capture_edges();

  TIMA0->COMMONREGS.CCLKCTL = GPTIMER_CCLKCTL_CLKEN_ENABLED;
  TIMA0->CPU_INT.IMASK = 0U;
  NVIC_ClearPendingIRQ(TIMA0_INT_IRQn);
  NVIC_EnableIRQ(TIMA0_INT_IRQn);
  TIMA0->COUNTERREGS.CTRCTL |= GPTIMER_CTRCTL_EN_ENABLED;
}

/*
 * @brief Configure CCP2 to capture both Echo signal edges.
 *
 * Capture mode stores the timer count when either edge transition occurs,
 * allowing the interrupt handler to calculate the Echo pulse duration.
 *
 * @return None.
 */
static void configure_capture_edges(void)
{
  TIMA0->COUNTERREGS.CCCTL_23[0] =
      (GPTIMER_CCCTL_23_CCUPD_IMMEDIATELY |
       GPTIMER_CCCTL_23_COC_CAPTURE |
       GPTIMER_CCCTL_23_ZCOND_CC_TRIG_NO_EFFECT |
       GPTIMER_CCCTL_23_LCOND_CC_TRIG_NO_EFFECT |
       GPTIMER_CCCTL_23_ACOND_TIMCLK |
       GPTIMER_CCCTL_23_CCOND_CC_TRIG_EDGE);
}

/*
 * @brief Enable the SW3/PB1 rising-edge interrupt.
 *
 * Clears any pending switch event, selects the rising-edge polarity, and
 * enables the GPIO and NVIC interrupt sources.
 *
 * @return None.
 */
static void configure_pb1_interrupt(void)
{
  /* Clear stale state before enabling the rising-edge interrupt. */
  GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
  GPIOB->POLARITY31_16 =
      (GPIOB->POLARITY31_16 & ~GPIO_POLARITY31_16_DIO18_MASK) |
      GPIO_POLARITY31_16_DIO18_RISE;
  GPIOB->CPU_INT.IMASK |= PB1_INTERRUPT_MASK;
  NVIC_ClearPendingIRQ(GPIOB_INT_IRQn);
  NVIC_EnableIRQ(GPIOB_INT_IRQn);
}

/*
 * @brief Trigger a measurement and capture the HC-SR04 Echo pulse.
 *
 * Clears prior capture state, emits the trigger pulse, and waits for both Echo
 * edges. The wait ends when a pulse is captured, the timeout expires, or SW3
 * requests shutdown.
 *
 * @param[out] pulse_width Receives the measured Echo pulse width in timer ticks
 *                         when the function returns true.
 * @return true if both Echo edges were captured; otherwise false.
 */
static bool capture_echo_pulse(uint32_t *pulse_width)
{
  uint32_t elapsed_ms = 0U;

  /* Reset the per-measurement state and clear stale capture interrupt flags. */
  echo_ready = false;
  echo_waiting_for_fall = false;
  echo_pulse_width = 0U;
  TIMA0->CPU_INT.ICLR = (GPTIMER_CPU_INT_ICLR_CCD2_CLR |
                         GPTIMER_CPU_INT_ICLR_CCU2_CLR);
  TIMA0->CPU_INT.IMASK = ECHO_INTERRUPT_MASK;

  /* Emit a 10 us high pulse to start a new ultrasonic measurement. */
  GPIOA->DOUT31_0 |= LED0_MASK;
  usec_delay(TRIGGER_PULSE_US);
  GPIOA->DOUT31_0 &= ~LED0_MASK;

  /* Poll in 1 ms intervals while the capture ISR records incoming edges. */
  while (!echo_ready && !stop_requested &&
         (elapsed_ms < ECHO_TIMEOUT_MS))
  {
    msec_delay(1U);
    elapsed_ms++;
  }

  TIMA0->CPU_INT.IMASK = 0U;

  if (echo_ready && !stop_requested)
  {
    /* Copy the ISR result only after both edges have been captured. */
    *pulse_width = echo_pulse_width;
    return true;
  }

  return false;
}

/*
 * @brief Format and display a distance reading on LCD line 2.
 *
 * Extracts decimal digits, writes them in reverse extraction order, appends
 * the millimeter unit, and pads the rest of the line to erase stale characters.
 *
 * @param[in] distance_mm Distance to display, in millimeters.
 * @return None.
 */
static void update_distance_display(uint32_t distance_mm)
{
  char digits[10];
  char line[LCD_LINE_LENGTH + 1U];
  uint8_t digit_count = 0U;
  uint8_t position = 0U;
  uint8_t index;
  uint32_t value = distance_mm;

  /* Repeated division extracts decimal digits from least significant first. */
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

/*
 * @brief Display a status message on LCD line 2.
 *
 * @param[in] status Null-terminated status text sized for the LCD row.
 * @return None.
 */
static void update_distance_status(const char *status)
{
  lcd_set_ddram_addr(LCD_LINE2_ADDR);
  lcd_write_string(status);
}

/*
 * @brief Update the expansion-board alarm LEDs.
 *
 * Turns LED4-LED7 on when the alarm threshold is met; otherwise turns the
 * LED bar off.
 *
 * @param[in] alarm_active true to turn on the alarm LEDs; false to turn them
 *                         off.
 * @return None.
 */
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

/*
 * @brief Wait between sensor measurements while checking for shutdown.
 *
 * Splits the interval into short delays so a switch request does not have to
 * wait for one long blocking delay to finish.
 *
 * @return None.
 */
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

/*
 * @brief Disable measurement peripherals and leave the board outputs inactive.
 *
 * Stops TIMA0, disables and clears its interrupt, disables the switch
 * interrupt, and turns off the trigger output and expansion-board indicators.
 *
 * @return None.
 */
static void stop_peripherals(void)
{
  /* Prevent an interrupt from accessing peripherals during shutdown. */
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

/*
 * @brief Handle TIMA0 CCP2 capture interrupts.
 *
 * Saves the first edge count as the Echo pulse start and treats the next edge
 * count as its end. The masked subtraction handles one 16-bit counter wrap;
 * a complete pulse sets echo_ready for the foreground measurement loop.
 *
 * @return None.
 */
void TIMA0_IRQHandler(void)
{
  uint32_t interrupt_index = TIMA0->CPU_INT.IIDX;
  uint32_t captured_count;

  if ((interrupt_index == GPTIMER_CPU_INT_IIDX_STAT_CCD2) ||
      (interrupt_index == GPTIMER_CPU_INT_IIDX_STAT_CCU2))
  {
    captured_count = TIMA0->COUNTERREGS.CC_23[0];

    /* Store the start on the first edge; calculate width on the next edge. */
    if (!echo_waiting_for_fall)
    {
      echo_start_count = captured_count;
      echo_waiting_for_fall = true;
    }
    else
    {
      /* Unsigned modulo subtraction gives the correct width across one wrap. */
      echo_pulse_width =
          (captured_count - echo_start_count) & TIMER_COUNTER_MASK;
      echo_waiting_for_fall = false;
      echo_ready = true;
      TIMA0->CPU_INT.IMASK = 0U;
    }
  }
}

/*
 * @brief Handle grouped GPIO interrupts and detect the SW3/PB1 event.
 *
 * Reads group interrupt status until no interrupt remains, latches a stop
 * request for the switch event, and clears that GPIO interrupt flag.
 *
 * @return None.
 */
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
