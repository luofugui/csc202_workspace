/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      final_main.c
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   Smart microwave oven simulation using the LaunchPad keypad, pushbuttons,
 *   LCD, ADC temperature input, simulated power setting, PWM buzzer, and
 *   28BYJ-48 stepper motor.
 *
 * HARDWARE NOTES:
 *   The temperature input uses ADC0 channel 5, as in Lab 10. The buzzer is
 *   driven in the Lab 9 passive-buzzer mode on PA28/TIMA0_CCP3, shared with
 *   LED-bar LD0. PA28 is used for PWM only while the buzzer is active.
 *   ULN2003 IN1-IN4 use PB6-PB9 (SPI CS0, MISO, MOSI, and CLK).
 *   PB6-PB9 are configured as GPIO outputs, not as an SPI bus. The motor is
 *   stepped by SysTick; TIMA0 PWM is used separately for the buzzer.
 *
 * CONTROL OVERVIEW:
 *   DIP SW1 ON means the door is open; DIP SW2 ON means emergency stop.
 *   PB1 starts/resumes cooking and PB2 pauses/resets it. Keypad digits enter
 *   MMSS, A changes the displayed power, * erases, and # resets.
 *   Power is a display-only setting; no heating power is generated.
 *   A completed countdown stops the motor, flashes the LED bar three times,
 *   then plays the melody. Opening the door pauses rather than auto-resuming.
 ******************************************************************************/

#include <stdbool.h>
#include <stdint.h>

#include <ti/devices/msp/msp.h>

#include "LaunchPad.h"
#include "adc.h"
#include "clock.h"
#include "demo_melodies.h"
#include "lcd1602.h"

/* SysTick supplies the shared millisecond clock; TIMA0 generates buzzer PWM. */
#define SYSTEM_CLOCK_HZ             (40000000U)
#define SYSTICK_RATE_HZ             (1000U)
#define BUZZER_PWM_TICK_HZ           (200000U)
#define BUZZER_FREQUENCY_HZ          (1000U)
#define BUZZER_PWM_PERIOD_TICKS      (BUZZER_PWM_TICK_HZ / BUZZER_FREQUENCY_HZ)
#define BUZZER_DUTY_PERCENT          (50U)
#define BUZZER_BEEP_ON_MS            (150U)
#define BUZZER_BEEP_GAP_MS           (150U)
#define THERMAL_ALARM_GAP_MS         (1000U)
#define MELODY_NOTE_GAP_MS           (20U)
#define BUZZER_BEEP_COUNT            (3U)
#define COOKING_COUNTDOWN_PERIOD_MS  (1000U)
#define COMPLETION_LED_ON_MS         (300U)
#define COMPLETION_LED_OFF_MS        (300U)
#define COMPLETION_FLASH_COUNT       (3U)
#define LED_BAR_ALL_MASK             ((1U << MAX_NUM_LEDS) - 1U)
/* Temperature fault/reset thresholds apply to the rounded Celsius reading. */
#define TEMPERATURE_ADC_CHANNEL     (5U)
#define TEMPERATURE_FAULT_C         (85)
#define TEMPERATURE_RECOVERY_C      (80)
#define ADC_SAMPLE_PERIOD_MS        (250U)
#define KEYPAD_DEBOUNCE_SAMPLES     (4U)
#define BUTTON_DEBOUNCE_SAMPLES     (4U)
#define MAIN_LOOP_DELAY_MS          (5U)
/* Four consecutive GPIOB bits drive ULN2003 IN1-IN4 in half-step sequence. */
#define STEPPER_STEP_INTERVAL_MS    (5U)
#define STEPPER_PIN_SHIFT           (6U)
#define STEPPER_PIN_MASK            (0x0FU << STEPPER_PIN_SHIFT)
#define MIN_POWER_PERCENT           (10U)
#define MAX_POWER_PERCENT           (100U)
#define TIME_DIGIT_COUNT            (4U)
#define DOOR_SWITCH_INDEX           (DIP_SW1_IDX)
#define ESTOP_SWITCH_INDEX          (DIP_SW2_IDX)

/* The state machine controls which inputs, outputs, and messages are active. */
typedef enum
{
  S_IDLE = 0,
  S_CONFIG,
  S_COOKING,
  S_PAUSED,
  S_COMPLETE,
  S_EMERGENCY_STOP,
  S_THERMAL_FAULT
} MicrowaveState_t;

typedef struct
{
  uint8_t candidate;
  uint8_t stable;
  uint8_t sample_count;
} KeyDebouncer_t;

typedef struct
{
  bool candidate;
  bool stable;
  uint8_t sample_count;
} ButtonDebouncer_t;

typedef enum
{
  BUZZER_STOPPED = 0,
  BUZZER_TONE_ON,
  BUZZER_BEEP_GAP,
  BUZZER_REPEAT_GAP,
  BUZZER_MELODY_NOTE,
  BUZZER_MELODY_GAP
} BuzzerPhase_t;

typedef enum
{
  COMPLETION_IDLE = 0,
  COMPLETION_LEDS_ON,
  COMPLETION_LEDS_OFF
} CompletionPhase_t;

/* Shared between the SysTick interrupt and the foreground control loop. */
static volatile bool adc_sample_due;
static volatile uint16_t adc_millisecond_count;
static volatile uint32_t system_milliseconds;
static volatile bool stepper_running;

/* Session data and deadlines are maintained by the foreground loop. */
static MicrowaveState_t current_state = S_IDLE;
static uint16_t remaining_seconds;
static uint16_t configured_seconds;
static uint16_t cooking_total_seconds;
static uint32_t cooking_deadline_ms;
static uint8_t time_digits[TIME_DIGIT_COUNT];
static uint8_t time_digit_count;
static uint8_t power_percent = MAX_POWER_PERCENT;
static int16_t temperature_c;
static bool temperature_valid;
static bool door_open_state;
static bool configured_time_valid = true;
static bool display_dirty = true;
static BuzzerPhase_t buzzer_phase = BUZZER_STOPPED;
static uint8_t buzzer_beeps_remaining;
static bool buzzer_repeats;
static bool buzzer_key_feedback;
static uint32_t buzzer_deadline_ms;
static uint8_t melody_index;
static CompletionPhase_t completion_phase = COMPLETION_IDLE;
static uint8_t completion_flashes_remaining;
static uint32_t completion_deadline_ms;
static bool display_cache_valid;
static char display_line_cache[LINES_PER_LCD][CHARACTERS_PER_LCD_LINE];

static KeyDebouncer_t keypad_debouncer =
{
  NO_KEY_PRESSED, NO_KEY_PRESSED, 0U
};
static ButtonDebouncer_t start_debouncer = {false, false, 0U};
static ButtonDebouncer_t stop_debouncer = {false, false, 0U};

static void configure_buzzer_gpio(void);
static void stepper_init(void);
static void stepper_stop(void);
static bool read_start_button(void);
static bool read_switch(uint8_t switch_index);
static char scan_keypad_event(void);
static bool debounce_button(ButtonDebouncer_t *debouncer, bool raw_state);
static void update_temperature(void);
static void process_key(char key);
static void append_time_digit(uint8_t digit);
static void erase_time_digit(void);
static bool update_configured_time(void);
static void begin_cooking(void);
static void pause_cooking(void);
static void service_cooking_countdown(void);
static void reset_to_idle(void);
static void enter_emergency_stop(void);
static void enter_thermal_fault(void);
static void clear_progress_bar(void);
static uint32_t get_progress_led_mask(void);
static void update_progress_led_bar(void);
static void restore_after_key_beep(void);
static void start_completion_alert(void);
static void service_completion_alert(void);
static void start_buzzer_alert(uint8_t beep_count, bool repeat, bool key_feedback);
static void start_key_beep(void);
static void start_completion_melody(void);
static void play_melody_note(void);
static void service_buzzer(void);
static void stop_buzzer(void);
static void start_buzzer_tone(void);
static void set_buzzer_frequency(uint16_t frequency);
static void refresh_display(void);
static void clear_display_line(char *line);
static void append_display_text(char *line, uint8_t *column, const char *text);
static void append_display_char(char *line, uint8_t *column, char character);
static void append_display_uint16(char *line, uint8_t *column, uint16_t value);
static void append_display_time(char *line, uint8_t *column);
static void append_display_temperature(char *line, uint8_t *column);
static void append_display_percent(char *line, uint8_t *column);
static void write_display_line(uint8_t address, const char *line, uint8_t cache_index);

/**
 * @brief Initialize the hardware and run the microwave control loop.
 * @return Does not return during normal operation.
 */
int main(void)
{
  /* Configure GPIO and peripherals before enabling the 1 ms interrupt. */
  clock_init_40mhz();
  launchpad_gpio_init();
  stepper_init();

  leds_init();
  leds_enable();
  keypad_init();
  dipsw_init();
  door_open_state = read_switch(DOOR_SWITCH_INDEX);

  I2C_mstr_init();
  lcd1602_init();
  ADC0_init(ADC12_MEMCTL_VRSEL_VDDA_VSSA);

  clear_progress_bar();
  update_temperature();
  sys_tick_init(SYSTEM_CLOCK_HZ / SYSTICK_RATE_HZ);

  refresh_display();
  display_dirty = false;

  for (;;)
  {
    bool door_open = read_switch(DOOR_SWITCH_INDEX);
    bool estop_active = read_switch(ESTOP_SWITCH_INDEX);
    bool start_pressed;
    bool stop_pressed;
    char key;

    if (door_open != door_open_state)
    {
      door_open_state = door_open;
      display_dirty = true;
    }

    /* Check interlocks before processing buttons or advancing the countdown. */
    if (estop_active)
    {
      enter_emergency_stop();
    }

    if ((current_state == S_COOKING) && (door_open != false))
    {
      pause_cooking();
    }

    /* ADC conversion runs in the foreground, not inside the interrupt. */
    if (adc_sample_due)
    {
      adc_sample_due = false;
      update_temperature();
      if ((temperature_valid != false) &&
          (temperature_c >= TEMPERATURE_FAULT_C) &&
          (current_state != S_EMERGENCY_STOP))
      {
        enter_thermal_fault();
      }
    }

    /* Debouncers emit one event for each stable press, not while held. */
    start_pressed =
        debounce_button(&start_debouncer, read_start_button());
    stop_pressed =
        debounce_button(&stop_debouncer, is_pb_down(PB2_IDX));
    key = scan_keypad_event();

    service_cooking_countdown();

    /* Stop takes priority over start; fault reset also requires safe inputs. */
    if (stop_pressed)
    {
      if (current_state == S_EMERGENCY_STOP)
      {
        if ((estop_active == false) && (door_open == false))
        {
          reset_to_idle();
        }
      }
      else if (current_state == S_THERMAL_FAULT)
      {
        if ((temperature_valid != false) &&
            (temperature_c < TEMPERATURE_RECOVERY_C) &&
            (door_open == false))
        {
          reset_to_idle();
        }
      }
      else if ((current_state == S_COOKING) ||
               (current_state == S_PAUSED))
      {
        if (current_state == S_COOKING)
        {
          pause_cooking();
        }
        else
        {
          reset_to_idle();
        }
      }
      else if ((current_state == S_CONFIG) ||
               (current_state == S_COMPLETE))
      {
        reset_to_idle();
      }
    }

    /* A closed door allows a valid new session or an explicitly resumed one. */
    if (start_pressed && !stop_pressed && (door_open == false))
    {
      if ((current_state == S_IDLE) || (current_state == S_CONFIG))
      {
        if ((configured_time_valid != false) &&
            (configured_seconds > 0U))
        {
          remaining_seconds = configured_seconds;
          begin_cooking();
        }
      }
      else if ((current_state == S_PAUSED) && (remaining_seconds > 0U))
      {
        begin_cooking();
      }
    }

    /* Keypad configuration is accepted only before cooking starts. */
    if ((key != '\0') &&
        ((current_state == S_IDLE) || (current_state == S_CONFIG)))
    {
      process_key(key);
    }

    /* Key feedback preempts the current buzzer sequence. */
    if (start_pressed || stop_pressed || (key != '\0'))
    {
      start_key_beep();
    }

    if (display_dirty)
    {
      refresh_display();
      display_dirty = false;
    }

    /* Deadline-driven services let alerts progress without blocking the loop. */
    service_buzzer();
    service_completion_alert();
    msec_delay(MAIN_LOOP_DELAY_MS);
  }
}

/**
 * @brief Maintain the 1 ms clock, schedule ADC sampling, and advance the motor.
 *
 * The existing SysTick interrupts every 1 ms. The ADC is only flagged here;
 * the foreground loop performs the conversion. Every 5 ticks, the motor moves
 * one half-step if the foreground has set stepper_running.
 */
void SysTick_Handler(void)
{
  /* Low bit = IN1/PB6, high bit = IN4/PB9. Adjacent patterns alternate
   * between one and two energized inputs: 1, 3, 2, 6, 4, C, 8, 9. */
  static const uint8_t step_patterns[] =
      {0x01U, 0x03U, 0x02U, 0x06U, 0x04U, 0x0CU, 0x08U, 0x09U};
  static uint8_t step_index;
  static uint8_t step_elapsed_ms;

  system_milliseconds++;
  adc_millisecond_count++;
  if (adc_millisecond_count >= ADC_SAMPLE_PERIOD_MS)
  {
    adc_millisecond_count = 0U;
    adc_sample_due = true;
  }

  if (stepper_running)
  {
    step_elapsed_ms++;
    if (step_elapsed_ms >= STEPPER_STEP_INTERVAL_MS)
    {
      /* Map the four sequence bits onto PB6-PB9; these are GPIO, not SPI. */
      uint32_t pattern = (uint32_t)step_patterns[step_index] << STEPPER_PIN_SHIFT;

      /* Atomic writes preserve keypad and LED outputs on the same GPIO port. */
      GPIOB->DOUTCLR31_0 = STEPPER_PIN_MASK & ~pattern;
      GPIOB->DOUTSET31_0 = pattern;
      step_index = (uint8_t)((step_index + 1U) % 8U);
      step_elapsed_ms = 0U;
    }
  }
  else
  {
    step_elapsed_ms = 0U;
  }
}

/**
 * @brief Configure PB6-PB9 as initially low outputs for the ULN2003 inputs.
 */
static void stepper_init(void)
{
  /* Clear output latches before enabling outputs to keep coils off at startup. */
  GPIOB->DOUTCLR31_0 = STEPPER_PIN_MASK;
  IOMUX->SECCFG.PINCM[IOMUX_PINCM23] =
      PINCM_GPIO_PIN_FUNC | IOMUX_PINCM_PC_CONNECTED;
  IOMUX->SECCFG.PINCM[IOMUX_PINCM24] =
      PINCM_GPIO_PIN_FUNC | IOMUX_PINCM_PC_CONNECTED;
  IOMUX->SECCFG.PINCM[IOMUX_PINCM25] =
      PINCM_GPIO_PIN_FUNC | IOMUX_PINCM_PC_CONNECTED;
  IOMUX->SECCFG.PINCM[IOMUX_PINCM26] =
      PINCM_GPIO_PIN_FUNC | IOMUX_PINCM_PC_CONNECTED;
  GPIOB->DOESET31_0 = STEPPER_PIN_MASK;
}

/**
 * @brief Stop future steps and de-energize all motor coils.
 */
static void stepper_stop(void)
{
  /* Disable future ISR steps before clearing all four driver inputs. */
  stepper_running = false;
  GPIOB->DOUTCLR31_0 = STEPPER_PIN_MASK;
}

/**
 * @brief Select the Lab 9 passive-buzzer path using the shared LED pins.
 */
static void configure_buzzer_gpio(void)
{
  IOMUX->SECCFG.PINCM[LED1_IOMUX] =
      PINCM_GPIO_PIN_FUNC | IOMUX_PINCM_PC_CONNECTED;
  IOMUX->SECCFG.PINCM[LED2_IOMUX] =
      PINCM_GPIO_PIN_FUNC | IOMUX_PINCM_PC_CONNECTED;
  GPIOA->DOESET31_0 = LED1_MASK;
  GPIOB->DOESET31_0 = LED2_MASK;

  /* Match the passive-buzzer path selected by Lab 9's melody mode. */
  GPIOA->DOUT31_0 &= ~LED1_MASK;
  GPIOB->DOUTSET31_0 = LED2_MASK;
}

/**
 * @brief Read the raw PB1 start-button state.
 * @return True while PB1 is pressed.
 */
static bool read_start_button(void)
{
  return is_pb_down(PB1_IDX);
}

/**
 * @brief Read one expansion-board DIP switch.
 * @param switch_index Switch index defined by the LaunchPad API.
 * @return True when the switch is in the ON position.
 */
static bool read_switch(uint8_t switch_index)
{
  uint8_t dip_switches = dipsw_read();
  /* dipsw_read packs SW1 into the most significant switch bit. */
  uint8_t bit_position =
      (uint8_t)(MAX_NUM_DIPSW - 1U - switch_index);

  return ((dip_switches & (uint8_t)(1U << bit_position)) != 0U);
}

/**
 * @brief Update a button debouncer and detect a stable press transition.
 * @param debouncer Persistent state for the button.
 * @param raw_state Current raw pressed state.
 * @return True once per debounced press; releases do not generate events.
 */
static bool debounce_button(ButtonDebouncer_t *debouncer, bool raw_state)
{
  /* A changed sample becomes a candidate; consecutive matches confirm it. */
  if (raw_state != debouncer->candidate)
  {
    debouncer->candidate = raw_state;
    debouncer->sample_count = 0U;
  }
  else if (debouncer->sample_count < BUTTON_DEBOUNCE_SAMPLES)
  {
    debouncer->sample_count++;
  }

  if ((debouncer->sample_count >= BUTTON_DEBOUNCE_SAMPLES) &&
      (debouncer->stable != debouncer->candidate))
  {
    debouncer->stable = debouncer->candidate;
    return debouncer->stable;
  }

  return false;
}

/**
 * @brief Scan and debounce the keypad.
 * @return The newly pressed key, or '\0' if there is no press event.
 */
static char scan_keypad_event(void)
{
  /* The LaunchPad scan result is an index into this key map, not ASCII. */
  static const char key_map[MAX_NUM_KEYPAD_KEYS + 1U] =
      "0123456789ABCD*#";
  uint8_t key = keypad_scan();

  if (key != keypad_debouncer.candidate)
  {
    keypad_debouncer.candidate = key;
    keypad_debouncer.sample_count = 0U;
  }
  else if (keypad_debouncer.sample_count < KEYPAD_DEBOUNCE_SAMPLES)
  {
    keypad_debouncer.sample_count++;
  }

  if ((keypad_debouncer.sample_count >= KEYPAD_DEBOUNCE_SAMPLES) &&
      (keypad_debouncer.stable != keypad_debouncer.candidate))
  {
    keypad_debouncer.stable = keypad_debouncer.candidate;
    if (keypad_debouncer.stable < MAX_NUM_KEYPAD_KEYS)
    {
      return key_map[keypad_debouncer.stable];
    }
  }

  return '\0';
}

/**
 * @brief Sample the thermistor and update the rounded Celsius reading.
 *
 * Mark the display dirty only when the displayed integer temperature changes.
 */
static void update_temperature(void)
{
  uint32_t adc_value = ADC0_in(TEMPERATURE_ADC_CHANNEL);
  float celsius = thermistor_calc_temperature((int)adc_value);
  int16_t new_temperature;

  /* Round positive and negative readings to the nearest whole degree. */
  if (celsius >= 0.0F)
  {
    new_temperature = (int16_t)(celsius + 0.5F);
  }
  else
  {
    new_temperature = (int16_t)(celsius - 0.5F);
  }
  if ((temperature_valid == false) || (new_temperature != temperature_c))
  {
    temperature_c = new_temperature;
    display_dirty = true;
  }
  temperature_valid = true;
}

/**
 * @brief Process a keypad event while the oven is idle or being configured.
 * @param key Digit, A for simulated power, * to erase, or # to reset.
 */
static void process_key(char key)
{
  if ((key >= '0') && (key <= '9'))
  {
    append_time_digit((uint8_t)(key - '0'));
  }
  else if (key == 'A')
  {
    /* This cycles a displayed value only; it does not drive a heater or motor. */
    power_percent = (uint8_t)(power_percent + 10U);
    if (power_percent > MAX_POWER_PERCENT)
    {
      power_percent = MIN_POWER_PERCENT;
    }
    display_dirty = true;
  }
  else if (key == '*')
  {
    erase_time_digit();
  }
  else if (key == '#')
  {
    reset_to_idle();
  }
}

/**
 * @brief Append a numeric digit to the configured MMSS time, if space remains.
 * @param digit Numeric digit from 0 to 9.
 */
static void append_time_digit(uint8_t digit)
{
  if (time_digit_count < TIME_DIGIT_COUNT)
  {
    time_digits[time_digit_count] = digit;
    time_digit_count++;
    current_state = S_CONFIG;
    configured_time_valid = update_configured_time();
    display_dirty = true;
  }
}

/**
 * @brief Remove the most recently entered time digit, if present.
 */
static void erase_time_digit(void)
{
  if (time_digit_count > 0U)
  {
    time_digit_count--;
    configured_time_valid = update_configured_time();
    current_state = (time_digit_count == 0U) ? S_IDLE : S_CONFIG;
    display_dirty = true;
  }
}

/**
 * @brief Convert the entered MMSS digits to seconds.
 * @return True if the seconds field is less than 60; false otherwise.
 */
static bool update_configured_time(void)
{
  uint16_t value = 0U;
  uint16_t minutes;
  uint16_t seconds;
  uint8_t index;

  /* Build an MMSS number, then reject seconds values from 60 through 99. */
  for (index = 0U; index < time_digit_count; index++)
  {
    value = (uint16_t)((value * 10U) + time_digits[index]);
  }

  minutes = (uint16_t)(value / 100U);
  seconds = (uint16_t)(value % 100U);
  if (seconds >= 60U)
  {
    configured_seconds = 0U;
    return false;
  }

  configured_seconds = (uint16_t)((minutes * 60U) + seconds);
  return true;
}

/**
 * @brief Start or resume cooking when the door and emergency switch permit it.
 *
 * A resumed session retains its original duration for progress calculation.
 */
static void begin_cooking(void)
{
  /* Re-read both interlocks immediately before enabling the motor. */
  if ((read_switch(DOOR_SWITCH_INDEX) != false) ||
      (read_switch(ESTOP_SWITCH_INDEX) != false))
  {
    return;
  }

  if (current_state != S_PAUSED)
  {
    cooking_total_seconds = remaining_seconds;
  }
  leds_init();
  leds_enable();
  update_progress_led_bar();
  /* Resume starts a fresh one-second interval; it does not auto-resume. */
  cooking_deadline_ms = system_milliseconds + COOKING_COUNTDOWN_PERIOD_MS;
  current_state = S_COOKING;
  stepper_running = true;
  display_dirty = true;
}

/**
 * @brief Stop the motor and retain the remaining time and LED progress.
 */
static void pause_cooking(void)
{
  /* Keep remaining_seconds and cooking_total_seconds for a later PB1 resume. */
  stepper_stop();
  leds_init();
  leds_enable();
  update_progress_led_bar();
  current_state = S_PAUSED;
  display_dirty = true;
}

/**
 * @brief Advance elapsed cooking seconds and start completion when time expires.
 */
static void service_cooking_countdown(void)
{
  uint32_t now = system_milliseconds;

  /* Catch up missed deadlines without accumulating main-loop timing drift.
   * Signed subtraction handles the millisecond counter wrapping around. */
  while ((current_state == S_COOKING) &&
         (remaining_seconds > 0U) &&
         ((int32_t)(now - cooking_deadline_ms) >= 0))
  {
    remaining_seconds--;
    cooking_deadline_ms += COOKING_COUNTDOWN_PERIOD_MS;
    update_progress_led_bar();
    display_dirty = true;

    if (remaining_seconds == 0U)
    {
      stepper_stop();
      current_state = S_COMPLETE;
      start_completion_alert();
      display_dirty = true;
    }
  }
}

/**
 * @brief Stop active outputs and clear the configured cooking session.
 */
static void reset_to_idle(void)
{
  stepper_stop();
  stop_buzzer();
  completion_phase = COMPLETION_IDLE;
  clear_progress_bar();
  cooking_total_seconds = 0U;
  current_state = S_IDLE;
  remaining_seconds = 0U;
  configured_seconds = 0U;
  time_digit_count = 0U;
  configured_time_valid = true;
  display_dirty = true;
}

/**
 * @brief Stop the motor and alerts, cancel the session, and latch emergency stop.
 */
static void enter_emergency_stop(void)
{
  stepper_stop();
  stop_buzzer();
  completion_phase = COMPLETION_IDLE;
  remaining_seconds = 0U;
  if (current_state != S_EMERGENCY_STOP)
  {
    clear_progress_bar();
    current_state = S_EMERGENCY_STOP;
    display_dirty = true;
  }
}

/**
 * @brief Stop cooking and start the repeating overtemperature alert.
 */
static void enter_thermal_fault(void)
{
  /* The main loop permits PB2 reset only below the recovery threshold. */
  stepper_stop();
  if (current_state != S_THERMAL_FAULT)
  {
    stop_buzzer();
    completion_phase = COMPLETION_IDLE;
    clear_progress_bar();
    current_state = S_THERMAL_FAULT;
    display_dirty = true;
    start_buzzer_alert(BUZZER_BEEP_COUNT, true, false);
  }
}

/**
 * @brief Restore LED-bar GPIO mode and turn all progress LEDs off.
 */
static void clear_progress_bar(void)
{
  leds_init();
  leds_enable();
  leds_off();
}

/**
 * @brief Calculate the LED-bar mask from elapsed and total cooking time.
 * @return A contiguous low-bit mask, starting with one LED for a valid session.
 */
static uint32_t get_progress_led_mask(void)
{
  uint32_t elapsed_seconds;
  uint32_t lit_led_count;

  if (cooking_total_seconds == 0U)
  {
    return 0U;
  }

  if (remaining_seconds >= cooking_total_seconds)
  {
    elapsed_seconds = 0U;
  }
  else
  {
    elapsed_seconds =
        (uint32_t)(cooking_total_seconds - remaining_seconds);
  }
  /* Reserve the first LED for the start and distribute the rest over time. */
  lit_led_count =
      1U + ((elapsed_seconds * (MAX_NUM_LEDS - 1U)) /
            cooking_total_seconds);
  if (lit_led_count > MAX_NUM_LEDS)
  {
    lit_led_count = MAX_NUM_LEDS;
  }

  /* Convert the LED count into contiguous low bits, such as 3 -> 0b111. */
  return (1U << lit_led_count) - 1U;
}

/**
 * @brief Display the current cooking progress on the LED bar.
 */
static void update_progress_led_bar(void)
{
  leds_on(get_progress_led_mask());
}

/**
 * @brief Restore LED-bar or thermal-alarm behavior after a key-feedback beep.
 *
 * The buzzer and LED bar share PA28, so the LEDs must be reconfigured after
 * the buzzer releases the pin.
 */
static void restore_after_key_beep(void)
{
  if ((current_state == S_COOKING) || (current_state == S_PAUSED))
  {
    leds_init();
    leds_enable();
    update_progress_led_bar();
  }
  else if ((current_state == S_IDLE) || (current_state == S_CONFIG) ||
           (current_state == S_EMERGENCY_STOP))
  {
    clear_progress_bar();
  }
  else if (current_state == S_COMPLETE)
  {
    leds_init();
    leds_enable();
    if (completion_phase == COMPLETION_LEDS_ON)
    {
      leds_on(LED_BAR_ALL_MASK);
    }
    else
    {
      leds_off();
    }
  }
  else if (current_state == S_THERMAL_FAULT)
  {
    start_buzzer_alert(BUZZER_BEEP_COUNT, true, false);
  }
}

/**
 * @brief Begin the all-LED completion flashing sequence.
 */
static void start_completion_alert(void)
{
  /* Finish the LED flashes before using the shared PA28 pin for the melody. */
  stop_buzzer();
  leds_init();
  leds_enable();
  leds_on(LED_BAR_ALL_MASK);
  completion_flashes_remaining = COMPLETION_FLASH_COUNT;
  completion_phase = COMPLETION_LEDS_ON;
  completion_deadline_ms = system_milliseconds + COMPLETION_LED_ON_MS;
}

/**
 * @brief Advance completion flashes and start the melody after the last flash.
 */
static void service_completion_alert(void)
{
  uint32_t now = system_milliseconds;

  if ((current_state != S_COMPLETE) ||
      (completion_phase == COMPLETION_IDLE) ||
      ((int32_t)(now - completion_deadline_ms) < 0))
  {
    return;
  }

  if (completion_phase == COMPLETION_LEDS_ON)
  {
    leds_off();
    completion_phase = COMPLETION_LEDS_OFF;
    completion_deadline_ms = now + COMPLETION_LED_OFF_MS;
  }
  else
  {
    completion_flashes_remaining--;
    if (completion_flashes_remaining > 0U)
    {
      leds_on(LED_BAR_ALL_MASK);
      completion_phase = COMPLETION_LEDS_ON;
      completion_deadline_ms = now + COMPLETION_LED_ON_MS;
    }
    else
    {
      completion_phase = COMPLETION_IDLE;
      start_completion_melody();
    }
  }
}

/**
 * @brief Start a nonblocking sequence of fixed-frequency buzzer beeps.
 * @param beep_count Number of beeps in the initial sequence; must be nonzero.
 * @param repeat Whether to repeat the alarm after a longer gap.
 * @param key_feedback Whether to restore the prior LED or alarm state afterward.
 */
static void start_buzzer_alert(
    uint8_t beep_count, bool repeat, bool key_feedback)
{
  /* motor0_* names belong to the LaunchPad PWM API; here they drive only the
   * buzzer on TIMA0/PA28, not the stepper on PB6-PB9. */
  stop_buzzer();
  leds_disable();
  motor0_init();
  configure_buzzer_gpio();
  motor0_pwm_init(BUZZER_PWM_PERIOD_TICKS, 0U);
  buzzer_repeats = repeat;
  buzzer_key_feedback = key_feedback;
  buzzer_beeps_remaining = beep_count;
  buzzer_phase = BUZZER_TONE_ON;
  start_buzzer_tone();
  buzzer_deadline_ms = system_milliseconds + BUZZER_BEEP_ON_MS;
}

/**
 * @brief Advance the nonblocking beep or melody state machine when due.
 */
static void service_buzzer(void)
{
  uint32_t now = system_milliseconds;

  if ((buzzer_phase == BUZZER_STOPPED) ||
      ((int32_t)(now - buzzer_deadline_ms) < 0))
  {
    return;
  }

  /* Each phase sets a deadline and returns; no melody or beep busy-wait. */
  switch (buzzer_phase)
  {
    case BUZZER_TONE_ON:
      motor0_set_pwm_dc(0U);
      buzzer_beeps_remaining--;
      if (buzzer_beeps_remaining > 0U)
      {
        buzzer_phase = BUZZER_BEEP_GAP;
        buzzer_deadline_ms = now + BUZZER_BEEP_GAP_MS;
      }
      else if (buzzer_repeats != false)
      {
        buzzer_phase = BUZZER_REPEAT_GAP;
        buzzer_deadline_ms = now + THERMAL_ALARM_GAP_MS;
      }
      else
      {
        bool key_feedback = buzzer_key_feedback;

        stop_buzzer();
        if (key_feedback)
        {
          restore_after_key_beep();
        }
      }
      break;

    case BUZZER_BEEP_GAP:
      buzzer_phase = BUZZER_TONE_ON;
      start_buzzer_tone();
      buzzer_deadline_ms = now + BUZZER_BEEP_ON_MS;
      break;

    case BUZZER_REPEAT_GAP:
      buzzer_beeps_remaining = BUZZER_BEEP_COUNT;
      buzzer_phase = BUZZER_TONE_ON;
      start_buzzer_tone();
      buzzer_deadline_ms = now + BUZZER_BEEP_ON_MS;
      break;

    case BUZZER_MELODY_NOTE:
      motor0_set_pwm_dc(0U);
      melody_index++;
      if (melody_index >= MARIO_LENGTH)
      {
        stop_buzzer();
      }
      else
      {
        buzzer_phase = BUZZER_MELODY_GAP;
        buzzer_deadline_ms = now + MELODY_NOTE_GAP_MS;
      }
      break;

    case BUZZER_MELODY_GAP:
      play_melody_note();
      break;

    case BUZZER_STOPPED:
    default:
      break;
  }
}

/**
 * @brief Configure the buzzer and begin the Mario completion melody.
 */
static void start_completion_melody(void)
{
  stop_buzzer();
  leds_disable();
  motor0_init();
  configure_buzzer_gpio();
  motor0_pwm_init(BUZZER_PWM_PERIOD_TICKS, 0U);
  melody_index = 0U;
  play_melody_note();
}

/**
 * @brief Start the current melody note or hold silence for a rest.
 */
static void play_melody_note(void)
{
  /* demo_melodies.h stores each note's frequency and duration; REST is silent. */
  const song_struct_t *note = &mario[melody_index];

  motor0_pwm_disable();
  if (note->freq != REST)
  {
    set_buzzer_frequency(note->freq);
    motor0_set_pwm_dc(BUZZER_DUTY_PERCENT);
    motor0_pwm_enable();
  }
  buzzer_phase = BUZZER_MELODY_NOTE;
  buzzer_deadline_ms = system_milliseconds + note->duration;
}

/**
 * @brief Cancel the current buzzer sequence and disable its PWM output.
 */
static void stop_buzzer(void)
{
  bool buzzer_was_active = (buzzer_phase != BUZZER_STOPPED);

  buzzer_phase = BUZZER_STOPPED;
  buzzer_beeps_remaining = 0U;
  buzzer_repeats = false;
  buzzer_key_feedback = false;
  if (buzzer_was_active)
  {
    motor0_set_pwm_dc(0U);
    motor0_pwm_disable();
  }
}

/**
 * @brief Replace the current buzzer sequence with one key-feedback beep.
 */
static void start_key_beep(void)
{
  start_buzzer_alert(1U, false, true);
}

/**
 * @brief Start the fixed-frequency PWM tone used for beep alerts.
 */
static void start_buzzer_tone(void)
{
  motor0_pwm_disable();
  set_buzzer_frequency(BUZZER_FREQUENCY_HZ);
  motor0_set_pwm_dc(BUZZER_DUTY_PERCENT);
  motor0_pwm_enable();
}

/**
 * @brief Set the PWM timer period for a buzzer frequency.
 * @param frequency Desired frequency in Hz; zero leaves the timer unchanged.
 */
static void set_buzzer_frequency(uint16_t frequency)
{
  uint32_t period_counts;

  if (frequency == 0U)
  {
    return;
  }

  period_counts = BUZZER_PWM_TICK_HZ / frequency;
  TIMA0->COUNTERREGS.LOAD =
      GPTIMER_LOAD_LD_MASK & (period_counts - 1U);
  TIMA0->COUNTERREGS.CTR = 0U;
}

/**
 * @brief Build the two LCD lines for the current state and write changes.
 *
 * Emergency-stop and thermal-fault messages take priority over the door-open
 * message; only changed characters are sent to the LCD.
 */
static void refresh_display(void)
{
  char line1[CHARACTERS_PER_LCD_LINE];
  char line2[CHARACTERS_PER_LCD_LINE];
  uint8_t column1 = 0U;
  uint8_t column2 = 0U;

  clear_display_line(line1);
  clear_display_line(line2);

  /* Fault screens override the door message; the door overrides normal states. */
  if ((door_open_state != false) &&
      (current_state != S_EMERGENCY_STOP) &&
      (current_state != S_THERMAL_FAULT))
  {
    append_display_text(line1, &column1, "DOOR OPEN");
    if (current_state == S_PAUSED)
    {
      append_display_text(line2, &column2, "COOK PAUSED");
    }
    else
    {
      append_display_text(line2, &column2, "CLOSE TO START");
    }
  }
  else
  {
    switch (current_state)
    {
      case S_IDLE:
        append_display_text(line1, &column1, "READY PWR");
        append_display_percent(line1, &column1);
        append_display_text(line2, &column2, "SET ");
        append_display_time(line2, &column2);
        append_display_char(line2, &column2, ' ');
        append_display_temperature(line2, &column2);
        break;

      case S_CONFIG:
        append_display_text(line1, &column1, "SET MMSS A=POWER");
        if (configured_time_valid == false)
        {
          append_display_text(line2, &column2, "INVALID MMSS");
        }
        else
        {
          append_display_time(line2, &column2);
          append_display_text(line2, &column2, " P");
          append_display_percent(line2, &column2);
        }
        break;

      case S_COOKING:
        append_display_time(line1, &column1);
        append_display_text(line1, &column1, " P");
        append_display_percent(line1, &column1);
        append_display_text(line2, &column2, "COOK ");
        append_display_temperature(line2, &column2);
        break;

      case S_PAUSED:
        append_display_text(line1, &column1, "PAUSED ");
        append_display_time(line1, &column1);
        append_display_char(line2, &column2, 'P');
        append_display_percent(line2, &column2);
        append_display_char(line2, &column2, ' ');
        append_display_temperature(line2, &column2);
        break;

      case S_COMPLETE:
        append_display_text(line1, &column1, "COOKING COMPLETE");
        append_display_text(line2, &column2, "PRESS STOP RESET");
        break;

      case S_EMERGENCY_STOP:
        append_display_text(line1, &column1, "EMERGENCY STOP");
        append_display_text(line2, &column2, "PB2 TO RESET");
        break;

      case S_THERMAL_FAULT:
        append_display_text(line1, &column1, "THERMAL FAULT:");
        append_display_text(line2, &column2, "OVERHEAT <80C");
        break;

      default:
        append_display_text(line1, &column1, "SYSTEM ERROR");
        append_display_text(line2, &column2, "HEATING OFF");
        break;
    }
  }

  write_display_line(LCD_LINE1_ADDR, line1, 0U);
  write_display_line(LCD_LINE2_ADDR, line2, 1U);
  display_cache_valid = true;
}

/**
 * @brief Fill an LCD line buffer with spaces.
 * @param line Buffer with room for CHARACTERS_PER_LCD_LINE characters.
 */
static void clear_display_line(char *line)
{
  uint8_t column;

  for (column = 0U; column < CHARACTERS_PER_LCD_LINE; column++)
  {
    line[column] = ' ';
  }
}

/**
 * @brief Append text to a fixed-width LCD line, truncating at the line end.
 * @param line LCD line buffer.
 * @param column Current column, updated as characters are appended.
 * @param text Null-terminated text to append.
 */
static void append_display_text(char *line, uint8_t *column, const char *text)
{
  while ((*text != '\0') && (*column < CHARACTERS_PER_LCD_LINE))
  {
    line[*column] = *text;
    (*column)++;
    text++;
  }
}

/**
 * @brief Append one character if the LCD line has room.
 * @param line LCD line buffer.
 * @param column Current column, incremented if the character is appended.
 * @param character Character to append.
 */
static void append_display_char(char *line, uint8_t *column, char character)
{
  if (*column < CHARACTERS_PER_LCD_LINE)
  {
    line[*column] = character;
    (*column)++;
  }
}

/**
 * @brief Append an unsigned integer in decimal to an LCD line.
 * @param line LCD line buffer.
 * @param column Current column, updated as characters are appended.
 * @param value Integer to format.
 */
static void append_display_uint16(char *line, uint8_t *column, uint16_t value)
{
  char digits[5];
  uint8_t length = 0U;

  do
  {
    digits[length] = (char)('0' + (value % 10U));
    length++;
    value = (uint16_t)(value / 10U);
  }
  while (value > 0U);

  while (length > 0U)
  {
    length--;
    append_display_char(line, column, digits[length]);
  }
}

/**
 * @brief Append configured or remaining time in MM:SS format.
 * @param line LCD line buffer.
 * @param column Current column, updated as characters are appended.
 */
static void append_display_time(char *line, uint8_t *column)
{
  uint16_t minutes = (uint16_t)(remaining_seconds / 60U);
  uint8_t seconds = (uint8_t)(remaining_seconds % 60U);

  if ((current_state == S_IDLE) || (current_state == S_CONFIG))
  {
    uint16_t value = 0U;
    uint8_t index;

    for (index = 0U; index < time_digit_count; index++)
    {
      value = (uint16_t)((value * 10U) + time_digits[index]);
    }
    minutes = (uint16_t)(value / 100U);
    seconds = (uint8_t)(value % 100U);
    if (seconds >= 60U)
    {
      minutes = 0U;
      seconds = 0U;
    }
  }

  if (minutes > 99U)
  {
    minutes = 99U;
  }
  append_display_char(line, column, (char)('0' + (minutes / 10U)));
  append_display_char(line, column, (char)('0' + (minutes % 10U)));
  append_display_char(line, column, ':');
  append_display_char(line, column, (char)('0' + (seconds / 10U)));
  append_display_char(line, column, (char)('0' + (seconds % 10U)));
}

/**
 * @brief Append the signed temperature in Celsius, or a placeholder if invalid.
 * @param line LCD line buffer.
 * @param column Current column, updated as characters are appended.
 */
static void append_display_temperature(char *line, uint8_t *column)
{
  int32_t absolute_temperature;

  append_display_text(line, column, "T:");
  if (temperature_valid == false)
  {
    append_display_text(line, column, "---C");
    return;
  }

  if (temperature_c < 0)
  {
    append_display_char(line, column, '-');
    absolute_temperature = -(int32_t)temperature_c;
  }
  else
  {
    absolute_temperature = temperature_c;
  }
  append_display_uint16(line, column, (uint16_t)absolute_temperature);
  append_display_char(line, column, 'C');
}

/**
 * @brief Append the simulated power percentage to an LCD line.
 * @param line LCD line buffer.
 * @param column Current column, updated as characters are appended.
 */
static void append_display_percent(char *line, uint8_t *column)
{
  append_display_uint16(line, column, power_percent);
  append_display_char(line, column, '%');
}

/**
 * @brief Write changed characters in one LCD line and update its cache.
 * @param address DDRAM address of the start of the LCD line.
 * @param line Fixed-width line buffer to display.
 * @param cache_index Index of the corresponding cached line.
 */
static void write_display_line(
    uint8_t address, const char *line, uint8_t cache_index)
{
  uint8_t column;

  /* Avoid clearing or rewriting unchanged characters to reduce flicker. */
  for (column = 0U; column < CHARACTERS_PER_LCD_LINE; column++)
  {
    if ((display_cache_valid == false) ||
        (display_line_cache[cache_index][column] != line[column]))
    {
      lcd_set_ddram_addr((uint8_t)(address + column));
      lcd_write_char((uint8_t)line[column]);
      display_line_cache[cache_index][column] = line[column];
    }
  }
}
