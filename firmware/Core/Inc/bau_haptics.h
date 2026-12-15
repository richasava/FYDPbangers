/**
 * @file    bau_haptics.h
 * @brief   Portable (HAL-free) BAU haptic PWM pattern generator (F7).
 *
 * Maps discrete HapticCommand event_ids onto vibration-pattern envelopes and
 * computes the instantaneous 0-255 PWM duty cycle on the 1 kHz master tick.
 */
#ifndef BAU_HAPTICS_H
#define BAU_HAPTICS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BAU_HAPTIC_NONE            = 0u,
    BAU_HAPTIC_HEARTBEAT_PULSE = 1u,
    BAU_HAPTIC_IMPACT_HIT      = 2u,
    BAU_HAPTIC_NEAR_MISS_RAMP  = 3u,
    BAU_HAPTIC_JUMPSCARE_BURST = 4u,
    BAU_HAPTIC_AMBIENT_TENSION = 5u
} bau_haptic_event_t;

typedef struct {
    bool     active;
    uint32_t event_id;
    uint8_t  intensity;     /* 0-255 target ceiling */
    uint32_t duration_ms;
    uint32_t elapsed_ms;
    uint8_t  current_pwm;   /* 0-255 instantaneous duty */
    uint32_t trigger_count;
} bau_haptics_t;

void bau_haptics_init(bau_haptics_t *h);

/** Trigger (or stop if duration_ms == 0 or intensity == 0) a haptic pattern. */
void bau_haptics_trigger(bau_haptics_t *h,
                         uint32_t event_id,
                         uint32_t intensity,
                         uint32_t duration_ms);

/** Advance haptic state by 1 ms and return the instantaneous 0-255 PWM duty. */
uint8_t bau_haptics_tick_1ms(bau_haptics_t *h);

#ifdef __cplusplus
}
#endif

#endif /* BAU_HAPTICS_H */
