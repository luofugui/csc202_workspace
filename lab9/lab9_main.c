/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      lab9_main.c
 * CREATE DATE:    2026-10-26
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   CSC202 Lab 9: PWM output and finite-state-machine mode selection.
 *   PB1 stops the program, and PB2 advances the operating mode.
 ******************************************************************************/

#include <stdint.h>

#include "LaunchPad.h"
#include "adc.h"
#include "clock.h"
#include "demo_melodies.h"
#include "lcd1602.h"
#include <ti/devices/msp/msp.h>


//-----------------------------------------------------------------------------
// Symbolic Constants
//-----------------------------------------------------------------------------

#define PB1_INTERRUPT_MASK DIP_SW3_MASK
#define PB2_INTERRUPT_MASK DIP_SW4_MASK
#define POTENTIOMETER_ADC_CHANNEL (7U)
#define ADC_12BIT_MAX (4095U)
#define PWM_TICK_FREQUENCY_HZ (200000U)
#define PWM_MIN_FREQUENCY_HZ (50U)
#define PWM_MAX_FREQUENCY_HZ (4000U)
#define DELAY_DEBOUNCE (10U)
#define FSM_UPDATE_DELAY_MS (10U)

typedef enum
{
  BUZZER_IDLE = 0,
  ACTIVE_DC_TEST,
  PASSIVE_DC_TEST,
  ACTIVE_DC_SWEEP,
  PASSIVE_FREQ_SWEEP,
  PLAY_MELODY
} fsm_state_t;

#define BUZZER_IDLE_MSG "Buzzers Disabled"
#define ACTIVE_DC_TEST_MSG "Active DC Test  "
#define PASSIVE_DC_TEST_MSG "Passive DC Test "
#define ACTIVE_DC_SWEEP_MSG "Active DC Sweep "
#define PASSIVE_FREQ_SWEEP_MSG "Passive F Sweep"
#define PLAY_MELODY_MSG "Play Melody"

//-----------------------------------------------------------------------------
// Interrupt Flags and Data
//-----------------------------------------------------------------------------

#define MELODY_COUNT (3U)
#define MELODY_NOTE_ON_PERCENT (90U)

static volatile bool pb1_stop_flag     = false;
static volatile bool pb2_press_pending = false;

// Current state of the finite state machine and its PWM settings
static fsm_state_t state         = BUZZER_IDLE;
static uint16_t    pwm_frequency = 50U;
static uint8_t     duty_cycle    = 50U;

// Melody selection: the song being played and the one that plays next
static uint8_t melody_number = 0U;
static uint8_t next_melody   = 0U;

//-----------------------------------------------------------------------------
// Function Prototypes
//-----------------------------------------------------------------------------

void        run_lab9(void);
static void lab9_pwm_gpio_init(void);
static void write_melody_name(void);
static void play_song(void);
static bool play_note(uint16_t frequency, uint16_t duration);
static bool wait_ms_or_abort(uint16_t duration_ms);
static void cleanup_lab9(void);
void        motor0_set_pwm_freq(uint16_t pwm_frequency);
static void display_pwm_values(uint16_t frequency_hz, uint8_t duty_cycle);
void        config_pb1_interrupt(void);
void        config_pb2_interrupt(void);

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
  keypad_init();
  ADC0_init(ADC12_MEMCTL_VRSEL_VDDA_VSSA);
  leds_init();

  motor0_init();
  lab9_pwm_gpio_init();
  leds_enable();
  motor0_pwm_init(PWM_TICK_FREQUENCY_HZ / PWM_MIN_FREQUENCY_HZ,
                  (PWM_TICK_FREQUENCY_HZ / PWM_MIN_FREQUENCY_HZ) / 2U);
  motor0_pwm_enable();

  run_lab9();

  motor0_pwm_disable();
  keypad_deinit();
  leds_disable();
  return 0;
}

static void lab9_pwm_gpio_init(void)
{
  IOMUX->SECCFG.PINCM[LED0_IOMUX] =
      IOMUX_PINCM3_PF_TIMA0_CCP3 | IOMUX_PINCM_PC_CONNECTED;

  IOMUX->SECCFG.PINCM[LED1_IOMUX] =
      PINCM_GPIO_PIN_FUNC | IOMUX_PINCM_PC_CONNECTED;
  GPIOA->DOUT31_0 |= LED1_MASK;
  GPIOA->DOESET31_0 = LED1_MASK;

  IOMUX->SECCFG.PINCM[LED2_IOMUX] =
      PINCM_GPIO_PIN_FUNC | IOMUX_PINCM_PC_CONNECTED;
  GPIOB->DOUT31_0 |= LED2_MASK;
  GPIOB->DOESET31_0 = LED2_MASK;
}
/**
 * @brief Cycles through the Lab 9 operating modes until PB1 is pressed.
 */
void run_lab9(void)
{
  bool     advance_state;
  bool     state_changed;
  uint8_t  key_val;
  uint32_t adc_value;
  uint32_t new_duty;
  uint32_t new_freq;

  lcd_clear();

  config_pb1_interrupt();
  config_pb2_interrupt();
  __enable_irq();

  state         = BUZZER_IDLE;
  state_changed = true;

  do
  {
    __disable_irq();
    advance_state     = pb2_press_pending;
    pb2_press_pending = false;
    __enable_irq();

    if (advance_state != false)
    {
      if (state == PLAY_MELODY)
      {
        state = BUZZER_IDLE;
      }
      else
      {
        state++;
      }
      state_changed = true;
    }

    // Each state sets itself up once on entry, then runs its periodic task
    switch (state)
    {
      case BUZZER_IDLE:
        if (state_changed != false)
        {
          pwm_frequency = 50U;
          duty_cycle    = 50U;
          GPIOA->DOUT31_0 &= ~LED1_MASK;
          GPIOB->DOUT31_0 &= ~LED2_MASK;
          lcd_set_ddram_addr(LCD_LINE1_ADDR);
          lcd_write_string(BUZZER_IDLE_MSG);
          display_pwm_values(pwm_frequency, duty_cycle);
          motor0_set_pwm_freq(pwm_frequency);
          motor0_set_pwm_dc(duty_cycle);
        }
        break;

      case ACTIVE_DC_TEST:
      case PASSIVE_DC_TEST:
        if (state_changed != false)
        {
          pwm_frequency = 1000U;
          duty_cycle    = 50U;
          lcd_set_ddram_addr(LCD_LINE1_ADDR);
          if (state == ACTIVE_DC_TEST)
          {
            GPIOA->DOUT31_0 |= LED1_MASK;
            GPIOB->DOUT31_0 &= ~LED2_MASK;
            lcd_write_string(ACTIVE_DC_TEST_MSG);
          }
          else
          {
            GPIOA->DOUT31_0 &= ~LED1_MASK;
            GPIOB->DOUT31_0 |= LED2_MASK;
            lcd_write_string(PASSIVE_DC_TEST_MSG);
          }
          display_pwm_values(pwm_frequency, duty_cycle);
          motor0_set_pwm_freq(pwm_frequency);
          motor0_set_pwm_dc(duty_cycle);
        }

        // Keypad sets the duty cycle
        key_val = keypad_scan();
        if (key_val != NO_KEY_PRESSED)
        {
          msec_delay(DELAY_DEBOUNCE);
          if (keypad_scan() == key_val)
          {
            duty_cycle = (uint8_t)(((uint16_t)key_val * 100U) / 15U);
            motor0_set_pwm_dc(duty_cycle);
            display_pwm_values(pwm_frequency, duty_cycle);
            wait_no_key_pressed();
            msec_delay(DELAY_DEBOUNCE);
          }
        }
        break;

      case ACTIVE_DC_SWEEP:
        if (state_changed != false)
        {
          pwm_frequency = 50U;
          duty_cycle    = 50U;
          GPIOA->DOUT31_0 |= LED1_MASK;
          GPIOB->DOUT31_0 &= ~LED2_MASK;
          lcd_set_ddram_addr(LCD_LINE1_ADDR);
          lcd_write_string(ACTIVE_DC_SWEEP_MSG);
          display_pwm_values(pwm_frequency, duty_cycle);
          motor0_set_pwm_freq(pwm_frequency);
          motor0_set_pwm_dc(duty_cycle);
        }

        // Potentiometer sets the duty cycle
        adc_value = ADC0_in(POTENTIOMETER_ADC_CHANNEL);
        new_duty  = (adc_value * 100U) / ADC_12BIT_MAX;
        if (new_duty != duty_cycle)
        {
          duty_cycle = new_duty;
          motor0_set_pwm_dc(duty_cycle);
          display_pwm_values(pwm_frequency, duty_cycle);
        }
        break;

      case PASSIVE_FREQ_SWEEP:
        if (state_changed != false)
        {
          pwm_frequency = 1000U;
          duty_cycle    = 50U;
          GPIOA->DOUT31_0 &= ~LED1_MASK;
          GPIOB->DOUT31_0 |= LED2_MASK;
          lcd_set_ddram_addr(LCD_LINE1_ADDR);
          lcd_write_string(PASSIVE_FREQ_SWEEP_MSG);
          display_pwm_values(pwm_frequency, duty_cycle);
          motor0_set_pwm_freq(pwm_frequency);
          motor0_set_pwm_dc(duty_cycle);
        }

        // Potentiometer sets the frequency
        adc_value = ADC0_in(POTENTIOMETER_ADC_CHANNEL);
        new_freq  = PWM_MIN_FREQUENCY_HZ +
                    (adc_value * (PWM_MAX_FREQUENCY_HZ - PWM_MIN_FREQUENCY_HZ)) /
                    ADC_12BIT_MAX;
        if (new_freq != pwm_frequency)
        {
          pwm_frequency = new_freq;
          motor0_set_pwm_freq(pwm_frequency);
          motor0_set_pwm_dc(duty_cycle);
          display_pwm_values(pwm_frequency, duty_cycle);
        }
        break;

      case PLAY_MELODY:
        if (state_changed != false)
        {
          GPIOA->DOUT31_0 &= ~LED1_MASK;
          GPIOB->DOUT31_0 |= LED2_MASK;
          lcd_set_ddram_addr(LCD_LINE1_ADDR);
          lcd_write_string(PLAY_MELODY_MSG);

          // Pick the next song, show its name, and play it once
          melody_number = next_melody;
          next_melody   = (uint8_t)((next_melody + 1U) % MELODY_COUNT);
          write_melody_name();
          play_song();

          // Song finished normally: stay silent until PB2 is pressed
          if ((pb2_press_pending == false) && (pb1_stop_flag == false))
          {
            lcd_set_ddram_addr(LCD_LINE2_ADDR);
            lcd_write_string("Done            ");
          }
        }
        break;

      default:
        break;
    }

    state_changed = false;
    msec_delay(FSM_UPDATE_DELAY_MS);
  } while (pb1_stop_flag == false);

  cleanup_lab9();

  lcd_clear();
  lcd_set_ddram_addr(LCD_LINE1_ADDR);
  lcd_write_string("Program Stopped");
}

static void write_melody_name(void)
{
  lcd_set_ddram_addr(LCD_LINE2_ADDR);

  switch (melody_number)
  {
    case 0:
      lcd_write_string("Imperial March");
      break;

    case 1:
      lcd_write_string("Mario Theme");
      break;

    default:
      lcd_write_string("Fur Elise");
      break;
  }
}

// Plays the song selected by melody_number; stops early on PB1 or PB2.
static void play_song(void)
{
  uint16_t i;
  bool     keep_playing = true;

  switch (melody_number)
  {
    case 0:
      for (i = 0; (i < IMPERIAL_MARCH_LENGTH) && (keep_playing != false); i++)
      {
        keep_playing =
            play_note(imperial_march[i].freq, imperial_march[i].duration);
      }
      break;

    case 1:
      for (i = 0; (i < MARIO_LENGTH) && (keep_playing != false); i++)
      {
        keep_playing = play_note(mario[i].freq, mario[i].duration);
      }
      break;

    default:
      for (i = 0; (i < FUR_ELISE_LENGTH) && (keep_playing != false); i++)
      {
        keep_playing = play_note(fur_elise[i].freq, fur_elise[i].duration);
      }
      break;
  }

  motor0_set_pwm_dc(0U);
}

// Plays one note (or rest); returns false if PB1 or PB2 interrupted it.
static bool play_note(uint16_t frequency, uint16_t duration)
{
  uint16_t on_ms =
      (uint16_t)(((uint32_t)duration * MELODY_NOTE_ON_PERCENT) / 100U);

  if (frequency == REST)
  {
    motor0_set_pwm_dc(0U);
    return wait_ms_or_abort(duration);
  }

  motor0_set_pwm_freq(frequency);
  motor0_set_pwm_dc(50U);
  if (wait_ms_or_abort(on_ms) == false)
  {
    return false;
  }

  // Short silence separates repeated notes
  motor0_set_pwm_dc(0U);
  return wait_ms_or_abort((uint16_t)(duration - on_ms));
}

// Waits duration_ms; returns false early if PB1 or PB2 was pressed.
static bool wait_ms_or_abort(uint16_t duration_ms)
{
  while (duration_ms > 0U)
  {
    if ((pb1_stop_flag != false) || (pb2_press_pending != false))
    {
      return false;
    }
    msec_delay(1U);
    duration_ms--;
  }
  return true;
}

static void cleanup_lab9(void)
{
  __disable_irq();
  GPIOB->CPU_INT.IMASK &= ~PB1_INTERRUPT_MASK;
  GPIOB->CPU_INT.ICLR = PB1_INTERRUPT_MASK;
  NVIC_DisableIRQ(GPIOB_INT_IRQn);
  GPIOA->CPU_INT.IMASK &= ~PB2_INTERRUPT_MASK;
  GPIOA->CPU_INT.ICLR = PB2_INTERRUPT_MASK;
  NVIC_DisableIRQ(GPIOA_INT_IRQn);
  GPIOA->DOUT31_0 &= ~LED1_MASK;
  GPIOB->DOUT31_0 &= ~LED2_MASK;
}

void motor0_set_pwm_freq(uint16_t pwm_frequency)
{
  uint32_t period_counts;

  if (pwm_frequency < PWM_MIN_FREQUENCY_HZ)
  {
    pwm_frequency = PWM_MIN_FREQUENCY_HZ;
  }
  else if (pwm_frequency > PWM_MAX_FREQUENCY_HZ)
  {
    pwm_frequency = PWM_MAX_FREQUENCY_HZ;
  }

  period_counts           = PWM_TICK_FREQUENCY_HZ / pwm_frequency;
  TIMA0->COUNTERREGS.LOAD = GPTIMER_LOAD_LD_MASK & (period_counts - 1U);
  TIMA0->COUNTERREGS.CTR  = 0U;
}

static void display_pwm_values(uint16_t frequency_hz, uint8_t duty_cycle)
{
  uint16_t divisor = 10000U;

  lcd_set_ddram_addr(LCD_LINE2_ADDR);
  lcd_write_string("F=");
  while (divisor > 0U)
  {
    lcd_write_char((char)('0' + ((frequency_hz / divisor) % 10U)));
    divisor = (uint16_t)(divisor / 10U);
  }
  lcd_write_string(" DC=");
  lcd_write_char((char)('0' + (duty_cycle / 100U)));
  lcd_write_char((char)('0' + ((duty_cycle / 10U) % 10U)));
  lcd_write_char((char)('0' + (duty_cycle % 10U)));
  lcd_write_char('%');
  lcd_write_char(' ');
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
 * @brief Records PB2 state-advance requests and PB1 stop requests.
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
      case CPUSS_INT_GROUP_IIDX_STAT_INT0:
        if ((GPIOA->CPU_INT.MIS & PB2_INTERRUPT_MASK) == PB2_INTERRUPT_MASK)
        {
          GPIOA->CPU_INT.ICLR = PB2_INTERRUPT_MASK;
          pb2_press_pending   = true;
        }
        break;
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