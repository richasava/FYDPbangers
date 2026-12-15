/**
 * @file    bau_haptics.c
 * @brief   BAU haptic pattern LUT & 1 ms PWM envelope evaluator (F7).
 */
#include "bau_haptics.h"
#include <string.h>

static uint8_t evaluate_envelope(uint32_t event_id, uint8_t intensity,
                                 uint32_t elapsed_ms, uint32_t duration_ms)
{
    if (duration_ms == 0u || intensity == 0u) {
        return 0u;
    }

    /* Normalized progress in [0, 1000] permille (64-bit numerator avoids overflow) */
    uint32_t permille = (uint32_t)(((uint64_t)elapsed_ms * 1000u) / (uint64_t)duration_ms);

    switch (event_id) {
    case BAU_HAPTIC_NONE:
        return 0u;

    case BAU_HAPTIC_HEARTBEAT_PULSE: {
        /* Lub-dub double pulse: 0-20% strong, 20-35% off, 35-55% medium, rest off */
        if (permille < 200u) return intensity;
        if (permille < 350u) return 0u;
        if (permille < 550u) return (uint8_t)((intensity * 7u) / 10u);
        return 0u;
    }

    case BAU_HAPTIC_IMPACT_HIT: {
        /* Sharp full-intensity attack, linear decay */
        uint32_t scale = 1000u - permille;
        return (uint8_t)((intensity * scale) / 1000u);
    }

    case BAU_HAPTIC_NEAR_MISS_RAMP: {
        /* Smooth ramp-up then ramp-down triangle */
        uint32_t scale = (permille < 500u) ? (permille * 2u) : ((1000u - permille) * 2u);
        return (uint8_t)((intensity * scale) / 1000u);
    }

    case BAU_HAPTIC_JUMPSCARE_BURST: {
        /* Full-power burst with rapid 50 ms on / 25 ms off strobe */
        uint32_t phase = elapsed_ms % 75u;
        return (phase < 50u) ? intensity : (uint8_t)(intensity / 4u);
    }

    case BAU_HAPTIC_AMBIENT_TENSION: {
        /* Low steady rumble at 50% of commanded intensity */
        return (uint8_t)(intensity / 2u);
    }

    default:
        /* Unknown event_id falls back to constant commanded intensity */
        return intensity;
    }
}

void bau_haptics_init(bau_haptics_t *h)
{
    if (!h) {
        return;
    }
    memset(h, 0, sizeof(*h));
}

void bau_haptics_trigger(bau_haptics_t *h,
                         uint32_t event_id,
                         uint32_t intensity,
                         uint32_t duration_ms)
{
    if (!h) {
        return;
    }
    if (intensity > 255u) {
        intensity = 255u;
    }
    h->event_id    = event_id;
    h->intensity   = (uint8_t)intensity;
    h->duration_ms = duration_ms;
    h->elapsed_ms  = 0u;

    if (event_id == BAU_HAPTIC_NONE || duration_ms == 0u || intensity == 0u) {
        h->active      = false;
        h->current_pwm = 0u;
        return;
    }

    h->active = true;
    h->trigger_count++;
    h->current_pwm = evaluate_envelope(h->event_id, h->intensity, 0u, h->duration_ms);
}

uint8_t bau_haptics_tick_1ms(bau_haptics_t *h)
{
    if (!h || !h->active) {
        return 0u;
    }

    if (h->elapsed_ms >= h->duration_ms) {
        h->active      = false;
        h->current_pwm = 0u;
        return 0u;
    }

    h->current_pwm = evaluate_envelope(h->event_id, h->intensity,
                                       h->elapsed_ms, h->duration_ms);
    h->elapsed_ms++;
    return h->current_pwm;
}
