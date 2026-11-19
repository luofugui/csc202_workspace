/*******************************************************************************
 * DESIGNER NAME:  Yanxin Luo
 * VERSION:        1.0
 * FILE NAME:      final_main.c
 *------------------------------------------------------------------------------
 * DESCRIPTION:
 *   Smart microwave oven simulation using the LaunchPad keypad, pushbuttons,
 *   LCD, ADC temperature input, simulated power setting, and PWM buzzer.
 *
 * HARDWARE NOTES:
 *   The temperature input uses ADC0 channel 5, as in Lab 10. The buzzer is
 *   driven in the Lab 9 passive-buzzer mode on PA28/TIMA0_CCP3, shared with
 *   LED-bar LD0. PA28 is used for PWM only while the buzzer is active.
 ******************************************************************************/

#include <stdbool.h>
#include <stdint.h>

#include <ti/devices/msp/msp.h>

#include "LaunchPad.h"
#include "adc.h"
#include "clock.h"
#include "demo_melodies.h"
#include "lcd1602.h"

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
#define TEMPERATURE_ADC_CHANNEL     (5U)
#define TEMPERATURE_FAULT_C         (85)
#define TEMPERATURE_RECOVERY_C      (80)
#define ADC_SAMPLE_PERIOD_MS        (250U)
#define KEYPAD_DEBOUNCE_SAMPLES     (4U)
#define BUTTON_DEBOUNCE_SAMPLES     (4U)
#define MAIN_LOOP_DELAY_MS          (5U)
#define MIN_POWER_PERCENT           (10U)
#define MAX_POWER_PERCENT           (100U)
#define TIME_DIGIT_COUNT            (4U)
#define DOOR_SWITCH_INDEX           (DIP_SW1_IDX)
#define ESTOP_SWITCH_INDEX          (DIP_SW2_IDX)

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

static volatile bool adc_sample_due;
static volatile uint16_t adc_millisecond_count;
static volatile uint32_t system_milliseconds;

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

int main(void)
{
  clock_init_40mhz();
  launchpad_gpio_init();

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

    if (estop_active)
    {
      enter_emergency_stop();
    }

    if ((current_state == S_COOKING) && (door_open != false))
    {
      pause_cooking();
    }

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

    start_pressed =
        debounce_button(&start_debouncer, read_start_button());
    stop_pressed =
        debounce_button(&stop_debouncer, is_pb_down(PB2_IDX));
    key = scan_keypad_event();

    service_cooking_countdown();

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

    if (start_pressed && (door_open == false))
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

    if ((key != '\0') &&
        ((current_state == S_IDLE) || (current_state == S_CONFIG)))
    {
      process_key(key);
    }

    if (start_pressed || stop_pressed || (key != '\0'))
    {
      start_key_beep();
    }

    if (display_dirty)
    {
      refresh_display();
      display_dirty = false;
    }

    service_buzzer();
    service_completion_alert();
    msec_delay(MAIN_LOOP_DELAY_MS);
  }
}

void SysTick_Handler(void)
{
  system_milliseconds++;
  adc_millisecond_count++;
  if (adc_millisecond_count >= ADC_SAMPLE_PERIOD_MS)
  {
    adc_millisecond_count = 0U;
    adc_sample_due = true;
  }
}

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
  GPIOB->DOUT31_0 |= LED2_MASK;
}

static bool read_start_button(void)
{
  return is_pb_down(PB1_IDX);
}

static bool read_switch(uint8_t switch_index)
{
  uint8_t dip_switches = dipsw_read();
  uint8_t bit_position =
      (uint8_t)(MAX_NUM_DIPSW - 1U - switch_index);

  return ((dip_switches & (uint8_t)(1U << bit_position)) != 0U);
}

static bool debounce_button(ButtonDebouncer_t *debouncer, bool raw_state)
{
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

static char scan_keypad_event(void)
{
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

static void update_temperature(void)
{
  uint32_t adc_value = ADC0_in(TEMPERATURE_ADC_CHANNEL);
  float celsius = thermistor_calc_temperature((int)adc_value);
  int16_t new_temperature;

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

static void process_key(char key)
{
  if ((key >= '0') && (key <= '9'))
  {
    append_time_digit((uint8_t)(key - '0'));
  }
  else if (key == 'A')
  {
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

static bool update_configured_time(void)
{
  uint16_t value = 0U;
  uint16_t minutes;
  uint16_t seconds;
  uint8_t index;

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

static void begin_cooking(void)
{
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
  cooking_deadline_ms = system_milliseconds + COOKING_COUNTDOWN_PERIOD_MS;
  current_state = S_COOKING;
  display_dirty = true;
}

static void pause_cooking(void)
{
  leds_init();
  leds_enable();
  update_progress_led_bar();
  current_state = S_PAUSED;
  display_dirty = true;
}

static void service_cooking_countdown(void)
{
  uint32_t now = system_milliseconds;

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
      current_state = S_COMPLETE;
      start_completion_alert();
      display_dirty = true;
    }
  }
}

static void reset_to_idle(void)
{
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

static void enter_emergency_stop(void)
{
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

static void enter_thermal_fault(void)
{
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

static void clear_progress_bar(void)
{
  leds_init();
  leds_enable();
  leds_off();
}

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
  lit_led_count =
      1U + ((elapsed_seconds * (MAX_NUM_LEDS - 1U)) /
            cooking_total_seconds);
  if (lit_led_count > MAX_NUM_LEDS)
  {
    lit_led_count = MAX_NUM_LEDS;
  }

  return (1U << lit_led_count) - 1U;
}

static void update_progress_led_bar(void)
{
  leds_on(get_progress_led_mask());
}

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

static void start_completion_alert(void)
{
  stop_buzzer();
  leds_init();
  leds_enable();
  leds_on(LED_BAR_ALL_MASK);
  completion_flashes_remaining = COMPLETION_FLASH_COUNT;
  completion_phase = COMPLETION_LEDS_ON;
  completion_deadline_ms = system_milliseconds + COMPLETION_LED_ON_MS;
}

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

static void start_buzzer_alert(
    uint8_t beep_count, bool repeat, bool key_feedback)
{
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

static void service_buzzer(void)
{
  uint32_t now = system_milliseconds;

  if ((buzzer_phase == BUZZER_STOPPED) ||
      ((int32_t)(now - buzzer_deadline_ms) < 0))
  {
    return;
  }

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

static void play_melody_note(void)
{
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

static void start_key_beep(void)
{
  start_buzzer_alert(1U, false, true);
}

static void start_buzzer_tone(void)
{
  motor0_pwm_disable();
  set_buzzer_frequency(BUZZER_FREQUENCY_HZ);
  motor0_set_pwm_dc(BUZZER_DUTY_PERCENT);
  motor0_pwm_enable();
}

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

static void refresh_display(void)
{
  char line1[CHARACTERS_PER_LCD_LINE];
  char line2[CHARACTERS_PER_LCD_LINE];
  uint8_t column1 = 0U;
  uint8_t column2 = 0U;

  clear_display_line(line1);
  clear_display_line(line2);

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

static void clear_display_line(char *line)
{
  uint8_t column;

  for (column = 0U; column < CHARACTERS_PER_LCD_LINE; column++)
  {
    line[column] = ' ';
  }
}

static void append_display_text(char *line, uint8_t *column, const char *text)
{
  while ((*text != '\0') && (*column < CHARACTERS_PER_LCD_LINE))
  {
    line[*column] = *text;
    (*column)++;
    text++;
  }
}

static void append_display_char(char *line, uint8_t *column, char character)
{
  if (*column < CHARACTERS_PER_LCD_LINE)
  {
    line[*column] = character;
    (*column)++;
  }
}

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

static void append_display_percent(char *line, uint8_t *column)
{
  append_display_uint16(line, column, power_percent);
  append_display_char(line, column, '%');
}

static void write_display_line(
    uint8_t address, const char *line, uint8_t cache_index)
{
  uint8_t column;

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
