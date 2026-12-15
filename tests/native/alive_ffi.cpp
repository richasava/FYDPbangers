/**
 * Thin C-ABI FFI bridge exposing the REAL compiled BAU (C), WCL (C + Nanopb + COBS),
 * and AGE (C++17 + UE5 AliveProto) production modules to Python tests & simulator.
 *
 * Zero duplicated algorithm logic: every function delegates directly to the real
 * source files under firmware/Core/Src/ and src_game/Source/ALIVEGame/Private/.
 */
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <thread>
#include <atomic>

extern "C" {
#include "alive.pb.h"
#include "bau_gsr.h"
#include "bau_haptics.h"
#include "bau_imu.h"
#include "bau_ppg.h"
#include "bau_scheduler.h"
#include "cobs.h"
#include "hal_mock.h"
#include "pb_decode.h"
#include "pb_encode.h"
#include "wcl.h"
}

#include "AliveProto.h"
#include "Core/AliveBiometricCalibration.h"
#include "Core/AliveEngagementFsm.h"
#include "Core/AliveHapticDispatcher.h"
#include "Core/AliveRingBuffer.h"

#ifdef _WIN32
#define ALIVE_EXPORT extern "C" __declspec(dllexport)
#else
#define ALIVE_EXPORT extern "C"
#endif

/* =========================================================================
 * 1. COBS (real firmware/Core/Src/cobs.c)
 * ========================================================================= */
ALIVE_EXPORT size_t ffi_cobs_encode(const uint8_t* src, size_t srclen, uint8_t* dst) {
    return cobs_encode(src, srclen, dst);
}

ALIVE_EXPORT size_t ffi_cobs_decode(const uint8_t* src, size_t srclen, uint8_t* dst) {
    return cobs_decode(src, srclen, dst);
}

ALIVE_EXPORT size_t ffi_cobs_decode_max(const uint8_t* src, size_t srclen, uint8_t* dst, size_t dstcap) {
    return cobs_decode_max(src, srclen, dst, dstcap);
}

ALIVE_EXPORT size_t ffi_cobs_encode_bufsize(size_t srclen) {
    return cobs_encode_bufsize(srclen);
}

/* =========================================================================
 * 2. Nanopb + UE5 AliveProto (real alive.pb.c + real AliveProto.cpp)
 * ========================================================================= */
typedef struct {
    uint32_t seq;
    uint32_t timestamp_ms;
    float    imu_roll;
    float    imu_pitch;
    float    imu_yaw;
    float    hr_bpm;
    float    gsr_conductance;
    uint8_t  imu_valid;
    uint8_t  hr_valid;
    uint8_t  gsr_valid;
} ffi_biometric_frame_t;

typedef struct {
    uint32_t event_id;
    uint32_t intensity;
    uint32_t duration_ms;
} ffi_haptic_cmd_t;

ALIVE_EXPORT size_t ffi_pb_biometric_max_size(void) { return alive_BiometricFrame_size; }
ALIVE_EXPORT size_t ffi_pb_haptic_max_size(void)    { return alive_HapticCommand_size; }

ALIVE_EXPORT int ffi_nanopb_encode_biometric(const ffi_biometric_frame_t* in,
                                             uint8_t* out_buf, size_t out_cap,
                                             size_t* out_len) {
    alive_BiometricFrame f = alive_BiometricFrame_init_zero;
    f.seq             = in->seq;
    f.timestamp_ms    = in->timestamp_ms;
    f.imu_roll        = in->imu_roll;
    f.imu_pitch       = in->imu_pitch;
    f.imu_yaw         = in->imu_yaw;
    f.hr_bpm          = in->hr_bpm;
    f.gsr_conductance = in->gsr_conductance;
    f.imu_valid       = in->imu_valid != 0;
    f.hr_valid        = in->hr_valid != 0;
    f.gsr_valid       = in->gsr_valid != 0;

    pb_ostream_t os = pb_ostream_from_buffer(out_buf, out_cap);
    if (!pb_encode(&os, alive_BiometricFrame_fields, &f)) {
        return 0;
    }
    *out_len = os.bytes_written;
    return 1;
}

ALIVE_EXPORT int ffi_nanopb_decode_biometric(const uint8_t* buf, size_t len,
                                             ffi_biometric_frame_t* out) {
    alive_BiometricFrame f = alive_BiometricFrame_init_zero;
    pb_istream_t is = pb_istream_from_buffer(buf, len);
    if (!pb_decode(&is, alive_BiometricFrame_fields, &f)) {
        return 0;
    }
    out->seq             = f.seq;
    out->timestamp_ms    = f.timestamp_ms;
    out->imu_roll        = f.imu_roll;
    out->imu_pitch       = f.imu_pitch;
    out->imu_yaw         = f.imu_yaw;
    out->hr_bpm          = f.hr_bpm;
    out->gsr_conductance = f.gsr_conductance;
    out->imu_valid       = f.imu_valid ? 1 : 0;
    out->hr_valid        = f.hr_valid ? 1 : 0;
    out->gsr_valid       = f.gsr_valid ? 1 : 0;
    return 1;
}

ALIVE_EXPORT int ffi_nanopb_encode_haptic(const ffi_haptic_cmd_t* in,
                                          uint8_t* out_buf, size_t out_cap,
                                          size_t* out_len) {
    alive_HapticCommand c = alive_HapticCommand_init_zero;
    c.event_id    = in->event_id;
    c.intensity   = in->intensity;
    c.duration_ms = in->duration_ms;

    pb_ostream_t os = pb_ostream_from_buffer(out_buf, out_cap);
    if (!pb_encode(&os, alive_HapticCommand_fields, &c)) {
        return 0;
    }
    *out_len = os.bytes_written;
    return 1;
}

ALIVE_EXPORT int ffi_nanopb_decode_haptic(const uint8_t* buf, size_t len,
                                          ffi_haptic_cmd_t* out) {
    alive_HapticCommand c = alive_HapticCommand_init_zero;
    pb_istream_t is = pb_istream_from_buffer(buf, len);
    if (!pb_decode(&is, alive_HapticCommand_fields, &c)) {
        return 0;
    }
    out->event_id    = c.event_id;
    out->intensity   = c.intensity;
    out->duration_ms = c.duration_ms;
    return 1;
}

ALIVE_EXPORT int ffi_ue5_decode_biometric(const uint8_t* buf, size_t len,
                                          ffi_biometric_frame_t* out) {
    TArray<uint8> arr(buf, static_cast<int32>(len));
    FAliveBiometricFrame f{};
    if (!AliveProto::DecodeBiometricFrame(arr, f)) {
        return 0;
    }
    out->seq             = static_cast<uint32_t>(f.Seq);
    out->timestamp_ms    = static_cast<uint32_t>(f.TimestampMs);
    out->imu_roll        = f.ImuRoll;
    out->imu_pitch       = f.ImuPitch;
    out->imu_yaw         = f.ImuYaw;
    out->hr_bpm          = f.HrBpm;
    out->gsr_conductance = f.GsrConductance;
    out->imu_valid       = f.bImuValid ? 1 : 0;
    out->hr_valid        = f.bHrValid ? 1 : 0;
    out->gsr_valid       = f.bGsrValid ? 1 : 0;
    return 1;
}

ALIVE_EXPORT int ffi_ue5_encode_haptic(uint32_t event_id, uint32_t intensity,
                                       uint32_t duration_ms,
                                       uint8_t* out_buf, size_t out_cap,
                                       size_t* out_len) {
    TArray<uint8> wire = AliveProto::EncodeHapticCommand(event_id, intensity, duration_ms);
    if (static_cast<size_t>(wire.Num()) > out_cap) {
        return 0;
    }
    if (wire.Num() > 0) {
        std::memcpy(out_buf, wire.GetData(), static_cast<size_t>(wire.Num()));
    }
    *out_len = static_cast<size_t>(wire.Num());
    return 1;
}

/* =========================================================================
 * 3. WCL + HAL Mock (real firmware/Core/Src/wcl.c + hal_mock.c)
 * ========================================================================= */
static uint8_t  g_cdc_buf[65536];
static size_t   g_cdc_len   = 0;
static uint32_t g_cdc_calls = 0;
static int      g_cdc_ok    = 1;

static bool ffi_cdc_tx_cb(const uint8_t* data, size_t len, void* ctx) {
    (void)ctx;
    g_cdc_calls++;
    if (!g_cdc_ok) return false;
    if (g_cdc_len + len <= sizeof(g_cdc_buf)) {
        std::memcpy(g_cdc_buf + g_cdc_len, data, len);
        g_cdc_len += len;
    }
    return true;
}

ALIVE_EXPORT void ffi_hal_reset(void) {
    hal_mock_reset();
    g_cdc_len   = 0;
    g_cdc_calls = 0;
    g_cdc_ok    = 1;
}
ALIVE_EXPORT void     ffi_hal_set_tick(uint32_t ms)           { hal_mock_set_tick(ms); }
ALIVE_EXPORT void     ffi_hal_advance_tick(uint32_t delta)    { hal_mock_advance_tick(delta); }
ALIVE_EXPORT void     ffi_hal_set_uart_init_status(int st)    { hal_mock_set_uart_init_status(static_cast<HAL_StatusTypeDef>(st)); }
ALIVE_EXPORT void     ffi_hal_set_uart_tx_status(int st)      { hal_mock_set_uart_tx_status(static_cast<HAL_StatusTypeDef>(st)); }
ALIVE_EXPORT int      ffi_hal_uart_inited(void)               { return hal_mock_uart_inited() ? 1 : 0; }
ALIVE_EXPORT uint32_t ffi_hal_uart_baud(void)                 { return hal_mock_uart_baud(); }
ALIVE_EXPORT uint32_t ffi_hal_gpio_pins(void)                 { return hal_mock_gpio_pins(); }
ALIVE_EXPORT uint32_t ffi_hal_gpio_alt(void)                  { return hal_mock_gpio_alt(); }
ALIVE_EXPORT uint32_t ffi_hal_tx_calls(void)                  { return hal_mock_tx_calls(); }
ALIVE_EXPORT size_t   ffi_hal_tx_len(void)                    { return hal_mock_tx_len(); }
ALIVE_EXPORT size_t   ffi_hal_tx_copy(uint8_t* dst, size_t cap) {
    size_t n = hal_mock_tx_len();
    if (n > cap) n = cap;
    if (n > 0) std::memcpy(dst, hal_mock_tx_data(), n);
    return n;
}
ALIVE_EXPORT void     ffi_hal_tx_clear(void)                  { hal_mock_tx_clear(); }

ALIVE_EXPORT void     ffi_cdc_set_ok(int ok)                  { g_cdc_ok = ok; }
ALIVE_EXPORT uint32_t ffi_cdc_calls(void)                     { return g_cdc_calls; }
ALIVE_EXPORT size_t   ffi_cdc_len(void)                       { return g_cdc_len; }
ALIVE_EXPORT size_t   ffi_cdc_copy(uint8_t* dst, size_t cap) {
    size_t n = g_cdc_len;
    if (n > cap) n = cap;
    if (n > 0) std::memcpy(dst, g_cdc_buf, n);
    return n;
}
ALIVE_EXPORT void     ffi_cdc_clear(void)                     { g_cdc_len = 0; }

ALIVE_EXPORT int ffi_wcl_init(void) { return WCL_Init() ? 1 : 0; }
ALIVE_EXPORT void ffi_wcl_set_transport(int mode) {
    if (mode == WCL_TRANSPORT_USB_CDC) {
        WCL_SetTransport(WCL_TRANSPORT_USB_CDC, ffi_cdc_tx_cb, nullptr);
    } else {
        WCL_SetTransport(WCL_TRANSPORT_UART, nullptr, nullptr);
    }
}
ALIVE_EXPORT int ffi_wcl_get_transport(void) { return static_cast<int>(WCL_GetTransport()); }
ALIVE_EXPORT int ffi_wcl_send_biometric(float roll, float pitch, float yaw, int imu_valid,
                                        float hr_bpm, int hr_valid,
                                        float gsr, int gsr_valid) {
    return WCL_SendBiometricFrame(roll, pitch, yaw, imu_valid != 0,
                                  hr_bpm, hr_valid != 0,
                                  gsr, gsr_valid != 0) ? 1 : 0;
}
ALIVE_EXPORT void ffi_wcl_rx_bytes(const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        WCL_RxByte(data[i]);
    }
}
ALIVE_EXPORT int ffi_wcl_poll_haptic(ffi_haptic_cmd_t* out) {
    return WCL_PollHapticCommand(&out->event_id, &out->intensity, &out->duration_ms) ? 1 : 0;
}
ALIVE_EXPORT void ffi_wcl_get_stats(wcl_stats_t* out) { WCL_GetStats(out); }

/* =========================================================================
 * 4. BAU DSP, Haptics & 1 kHz Scheduler (real firmware/Core/Src/bau_*.c)
 * ========================================================================= */
ALIVE_EXPORT bau_imu_t* ffi_imu_new(void) {
    auto* p = new bau_imu_t();
    bau_imu_init(p);
    return p;
}
ALIVE_EXPORT void ffi_imu_free(bau_imu_t* p) { delete p; }
ALIVE_EXPORT void ffi_imu_accel_to_tilt(int16_t ax, int16_t ay, int16_t az,
                                        float* roll, float* pitch) {
    bau_imu_accel_to_tilt(ax, ay, az, roll, pitch);
}
ALIVE_EXPORT void ffi_imu_calib_begin(bau_imu_t* p, uint16_t n) { bau_imu_calib_begin(p, n); }
ALIVE_EXPORT int  ffi_imu_calib_feed(bau_imu_t* p, int16_t ax, int16_t ay, int16_t az,
                                     int16_t gx, int16_t gy, int16_t gz) {
    return bau_imu_calib_feed(p, ax, ay, az, gx, gy, gz) ? 1 : 0;
}
ALIVE_EXPORT void ffi_imu_update(bau_imu_t* p, int16_t ax, int16_t ay, int16_t az,
                                 int16_t gx, int16_t gy, int16_t gz, float dt_s) {
    bau_imu_update(p, ax, ay, az, gx, gy, gz, dt_s);
}
ALIVE_EXPORT void ffi_imu_invalidate(bau_imu_t* p) { bau_imu_invalidate(p); }
ALIVE_EXPORT void ffi_imu_state(const bau_imu_t* p, float* roll, float* pitch, float* yaw,
                                float* roll_off, float* pitch_off, float* gz_bias,
                                int* calibrated, int* valid) {
    *roll       = p->roll_deg;
    *pitch      = p->pitch_deg;
    *yaw        = p->yaw_deg;
    *roll_off   = p->roll_offset;
    *pitch_off  = p->pitch_offset;
    *gz_bias    = p->gz_bias;
    *calibrated = p->calibrated ? 1 : 0;
    *valid      = p->valid ? 1 : 0;
}

ALIVE_EXPORT bau_ppg_t* ffi_ppg_new(void) {
    auto* p = new bau_ppg_t();
    bau_ppg_init(p);
    return p;
}
ALIVE_EXPORT void  ffi_ppg_free(bau_ppg_t* p)                   { delete p; }
ALIVE_EXPORT float ffi_ppg_filter_sample(bau_ppg_t* p, float x) { return bau_ppg_filter_sample(p, x); }
ALIVE_EXPORT int   ffi_ppg_update(bau_ppg_t* p, float x)        { return bau_ppg_update(p, x) ? 1 : 0; }
ALIVE_EXPORT void  ffi_ppg_invalidate(bau_ppg_t* p)             { bau_ppg_invalidate(p); }
ALIVE_EXPORT void  ffi_ppg_state(const bau_ppg_t* p, float* hr_bpm, int* hr_valid, float* peak_env) {
    *hr_bpm   = p->hr_bpm;
    *hr_valid = p->hr_valid ? 1 : 0;
    *peak_env = p->peak_env;
}

ALIVE_EXPORT bau_gsr_t* ffi_gsr_new(void) {
    auto* p = new bau_gsr_t();
    bau_gsr_init(p);
    return p;
}
ALIVE_EXPORT void ffi_gsr_free(bau_gsr_t* p)                       { delete p; }
ALIVE_EXPORT void ffi_gsr_calib_begin(bau_gsr_t* p, uint16_t n)    { bau_gsr_calib_begin(p, n); }
ALIVE_EXPORT int  ffi_gsr_set_baseline(bau_gsr_t* p, float us)     { return bau_gsr_set_baseline(p, us) ? 1 : 0; }
ALIVE_EXPORT int  ffi_gsr_update(bau_gsr_t* p, float us)           { return bau_gsr_update(p, us) ? 1 : 0; }
ALIVE_EXPORT void ffi_gsr_state(const bau_gsr_t* p, float* baseline, float* filtered,
                                float* normalized, int* calibrated, int* valid) {
    *baseline   = p->baseline_us;
    *filtered   = p->filtered_us;
    *normalized = p->normalized;
    *calibrated = p->calibrated ? 1 : 0;
    *valid      = p->valid ? 1 : 0;
}

ALIVE_EXPORT bau_haptics_t* ffi_haptics_new(void) {
    auto* p = new bau_haptics_t();
    bau_haptics_init(p);
    return p;
}
ALIVE_EXPORT void    ffi_haptics_free(bau_haptics_t* p) { delete p; }
ALIVE_EXPORT void    ffi_haptics_trigger(bau_haptics_t* p, uint32_t eid, uint32_t inten, uint32_t dur) {
    bau_haptics_trigger(p, eid, inten, dur);
}
ALIVE_EXPORT uint8_t ffi_haptics_tick_1ms(bau_haptics_t* p) { return bau_haptics_tick_1ms(p); }
ALIVE_EXPORT void    ffi_haptics_state(const bau_haptics_t* p, int* active, uint8_t* intensity, uint8_t* pwm) {
    *active    = p->active ? 1 : 0;
    *intensity = p->intensity;
    *pwm       = p->current_pwm;
}

/* Scheduler wrapper with Python-inspectable counts & sensor inputs */
struct FfiScheduler {
    bau_scheduler_t sched{};
    int16_t  ax = 0, ay = 0, az = 16384, gx = 0, gy = 0, gz = 0;
    int      imu_ok = 1;
    float    ppg_raw = 0.0f;
    int      ppg_ok = 1;
    float    gsr_us = 2.0f;
    int      gsr_ok = 1;
    int      send_via_wcl = 0;

    uint32_t imu_reads  = 0;
    uint32_t ppg_reads  = 0;
    uint32_t gsr_reads  = 0;
    uint32_t pwm_writes = 0;
    uint32_t frames     = 0;
    uint8_t  last_pwm   = 0;
    ffi_biometric_frame_t last_frame{};
};

static bool sched_read_imu(void* ctx, int16_t* ax, int16_t* ay, int16_t* az,
                           int16_t* gx, int16_t* gy, int16_t* gz) {
    auto* s = static_cast<FfiScheduler*>(ctx);
    s->imu_reads++;
    if (!s->imu_ok) return false;
    *ax = s->ax; *ay = s->ay; *az = s->az;
    *gx = s->gx; *gy = s->gy; *gz = s->gz;
    return true;
}
static bool sched_read_ppg(void* ctx, float* raw) {
    auto* s = static_cast<FfiScheduler*>(ctx);
    s->ppg_reads++;
    if (!s->ppg_ok) return false;
    *raw = s->ppg_raw;
    return true;
}
static bool sched_read_gsr(void* ctx, float* us) {
    auto* s = static_cast<FfiScheduler*>(ctx);
    s->gsr_reads++;
    if (!s->gsr_ok) return false;
    *us = s->gsr_us;
    return true;
}
static void sched_set_pwm(void* ctx, uint8_t duty) {
    auto* s = static_cast<FfiScheduler*>(ctx);
    s->pwm_writes++;
    s->last_pwm = duty;
}
static bool sched_send_frame(void* ctx, float r, float p, float y, bool iv,
                             float hr, bool hv, float g, bool gv) {
    auto* s = static_cast<FfiScheduler*>(ctx);
    s->frames++;
    s->last_frame.seq             = s->frames - 1u;
    s->last_frame.timestamp_ms    = s->sched.tick_ms;
    s->last_frame.imu_roll        = r;
    s->last_frame.imu_pitch       = p;
    s->last_frame.imu_yaw         = y;
    s->last_frame.imu_valid       = iv ? 1 : 0;
    s->last_frame.hr_bpm          = hr;
    s->last_frame.hr_valid        = hv ? 1 : 0;
    s->last_frame.gsr_conductance = g;
    s->last_frame.gsr_valid       = gv ? 1 : 0;
    if (s->send_via_wcl) {
        return WCL_SendBiometricFrame(r, p, y, iv, hr, hv, g, gv);
    }
    return true;
}
static bool sched_poll_haptic(void* ctx, uint32_t* eid, uint32_t* inten, uint32_t* dur) {
    auto* s = static_cast<FfiScheduler*>(ctx);
    if (s->send_via_wcl) {
        return WCL_PollHapticCommand(eid, inten, dur);
    }
    return false;
}

ALIVE_EXPORT FfiScheduler* ffi_sched_new(int wire_wcl) {
    auto* s = new FfiScheduler();
    s->send_via_wcl = wire_wcl;
    bau_io_ops_t io = {
        sched_read_imu, sched_read_ppg, sched_read_gsr,
        sched_set_pwm, sched_send_frame, sched_poll_haptic, s
    };
    bau_scheduler_init(&s->sched, &io);
    return s;
}
ALIVE_EXPORT void ffi_sched_free(FfiScheduler* s) { delete s; }
ALIVE_EXPORT void ffi_sched_set_sensors(FfiScheduler* s,
                                        int16_t ax, int16_t ay, int16_t az,
                                        int16_t gx, int16_t gy, int16_t gz, int imu_ok,
                                        float ppg_raw, int ppg_ok,
                                        float gsr_us, int gsr_ok) {
    s->ax = ax; s->ay = ay; s->az = az;
    s->gx = gx; s->gy = gy; s->gz = gz; s->imu_ok = imu_ok;
    s->ppg_raw = ppg_raw; s->ppg_ok = ppg_ok;
    s->gsr_us  = gsr_us;  s->gsr_ok = gsr_ok;
}
ALIVE_EXPORT void ffi_sched_calib_begin(FfiScheduler* s, uint16_t imu_samples, uint16_t gsr_samples) {
    if (imu_samples > 0) bau_imu_calib_begin(&s->sched.imu, imu_samples);
    if (gsr_samples > 0) bau_gsr_calib_begin(&s->sched.gsr, gsr_samples);
}
ALIVE_EXPORT void ffi_sched_tick_1ms(FfiScheduler* s) {
    if (s->send_via_wcl) {
        hal_mock_set_tick(s->sched.tick_ms);
    }
    bau_scheduler_tick_1ms(&s->sched);
}
ALIVE_EXPORT void ffi_sched_stats(const FfiScheduler* s,
                                  uint32_t* imu_reads, uint32_t* ppg_reads,
                                  uint32_t* gsr_reads, uint32_t* pwm_writes,
                                  uint32_t* frames, uint8_t* last_pwm,
                                  ffi_biometric_frame_t* last_frame) {
    *imu_reads  = s->imu_reads;
    *ppg_reads  = s->ppg_reads;
    *gsr_reads  = s->gsr_reads;
    *pwm_writes = s->pwm_writes;
    *frames     = s->frames;
    *last_pwm   = s->last_pwm;
    if (last_frame) *last_frame = s->last_frame;
}

/* =========================================================================
 * 5. AGE Core C++17 (real AliveRingBuffer/Calibration/FSM/HapticDispatcher)
 * ========================================================================= */
using BioRing = alive::RingBuffer<alive::BiometricSample, 256>;

static alive::BiometricSample to_cpp_sample(const ffi_biometric_frame_t* in) {
    alive::BiometricSample s{};
    s.seq             = in->seq;
    s.timestamp_ms    = in->timestamp_ms;
    s.imu_roll        = in->imu_roll;
    s.imu_pitch       = in->imu_pitch;
    s.imu_yaw         = in->imu_yaw;
    s.hr_bpm          = in->hr_bpm;
    s.gsr_conductance = in->gsr_conductance;
    s.imu_valid       = in->imu_valid != 0;
    s.hr_valid        = in->hr_valid != 0;
    s.gsr_valid       = in->gsr_valid != 0;
    return s;
}

static ffi_biometric_frame_t from_cpp_sample(const alive::BiometricSample& s) {
    ffi_biometric_frame_t out{};
    out.seq             = s.seq;
    out.timestamp_ms    = s.timestamp_ms;
    out.imu_roll        = s.imu_roll;
    out.imu_pitch       = s.imu_pitch;
    out.imu_yaw         = s.imu_yaw;
    out.hr_bpm          = s.hr_bpm;
    out.gsr_conductance = s.gsr_conductance;
    out.imu_valid       = s.imu_valid ? 1 : 0;
    out.hr_valid        = s.hr_valid ? 1 : 0;
    out.gsr_valid       = s.gsr_valid ? 1 : 0;
    return out;
}

ALIVE_EXPORT BioRing* ffi_rb_new(void) { return new BioRing(); }
ALIVE_EXPORT void     ffi_rb_free(BioRing* rb) { delete rb; }
ALIVE_EXPORT void     ffi_rb_reset(BioRing* rb) { rb->Reset(); }
ALIVE_EXPORT size_t   ffi_rb_capacity(void) { return BioRing::MaxCapacity(); }
ALIVE_EXPORT size_t   ffi_rb_size(const BioRing* rb) { return rb->Size(); }
ALIVE_EXPORT uint64_t ffi_rb_dropped(const BioRing* rb) { return rb->DroppedCount(); }
ALIVE_EXPORT size_t   ffi_rb_hwm(const BioRing* rb) { return rb->HighWaterMark(); }
ALIVE_EXPORT int      ffi_rb_push(BioRing* rb, const ffi_biometric_frame_t* item) {
    return rb->TryPush(to_cpp_sample(item)) ? 1 : 0;
}
ALIVE_EXPORT int ffi_rb_pop(BioRing* rb, ffi_biometric_frame_t* out) {
    alive::BiometricSample s{};
    if (!rb->TryPop(s)) return 0;
    *out = from_cpp_sample(s);
    return 1;
}
ALIVE_EXPORT size_t ffi_rb_drain_latest(BioRing* rb, ffi_biometric_frame_t* out) {
    alive::BiometricSample s{};
    size_t n = rb->DrainLatest(s);
    if (n > 0) *out = from_cpp_sample(s);
    return n;
}

/** Real 2-thread SPSC stress test executed natively without Python GIL interference. */
ALIVE_EXPORT int ffi_rb_stress_spsc(uint32_t total_items) {
    alive::RingBuffer<uint32_t, 256> rb;
    std::atomic<bool> ok{true};

    std::thread producer([&]() {
        for (uint32_t i = 0; i < total_items; ++i) {
            while (!rb.TryPush(i)) {
                std::this_thread::yield();
            }
        }
    });
    std::thread consumer([&]() {
        uint32_t expected = 0;
        while (expected < total_items) {
            uint32_t v = 0;
            if (rb.TryPop(v)) {
                if (v != expected) {
                    ok.store(false);
                    break;
                }
                expected++;
            } else {
                std::this_thread::yield();
            }
        }
    });
    producer.join();
    consumer.join();
    return (ok.load() && rb.Empty()) ? 1 : 0;
}

typedef struct {
    int   calibrated;
    int   degraded;
    float z_hr;
    float z_gsr;
    float z_motion;
    float z_composite;
    float motion_activity;
} ffi_zscore_t;

ALIVE_EXPORT alive::BiometricCalibrator* ffi_cal_new(void) { return new alive::BiometricCalibrator(); }
ALIVE_EXPORT void ffi_cal_free(alive::BiometricCalibrator* c) { delete c; }
ALIVE_EXPORT void ffi_cal_reset(alive::BiometricCalibrator* c) { c->Reset(); }
ALIVE_EXPORT void ffi_cal_ingest(alive::BiometricCalibrator* c,
                                 const ffi_biometric_frame_t* sample,
                                 uint32_t now_ms,
                                 ffi_zscore_t* out) {
    alive::ZScoreOutput z = c->Ingest(to_cpp_sample(sample), now_ms);
    out->calibrated      = z.calibrated ? 1 : 0;
    out->degraded        = z.degraded ? 1 : 0;
    out->z_hr            = z.z_hr;
    out->z_gsr           = z.z_gsr;
    out->z_motion        = z.z_motion;
    out->z_composite     = z.z_composite;
    out->motion_activity = z.motion_activity;
}
ALIVE_EXPORT void ffi_cal_info(const alive::BiometricCalibrator* c,
                               int* calibrated, uint32_t* elapsed_ms,
                               double* hr_mean, double* hr_std, int* hr_valid,
                               double* gsr_mean, double* gsr_std, int* gsr_valid) {
    *calibrated = c->IsCalibrated() ? 1 : 0;
    *elapsed_ms = c->CalibrationElapsedMs();
    *hr_mean    = c->HrBaseline().mean;
    *hr_std     = c->HrBaseline().stddev;
    *hr_valid   = c->HrBaseline().valid ? 1 : 0;
    *gsr_mean   = c->GsrBaseline().mean;
    *gsr_std    = c->GsrBaseline().stddev;
    *gsr_valid  = c->GsrBaseline().valid ? 1 : 0;
}

ALIVE_EXPORT alive::EngagementFsm* ffi_fsm_new(void) { return new alive::EngagementFsm(); }
ALIVE_EXPORT void     ffi_fsm_free(alive::EngagementFsm* f) { delete f; }
ALIVE_EXPORT void     ffi_fsm_reset(alive::EngagementFsm* f, uint8_t tier) {
    f->Reset(static_cast<alive::EngagementTier>(tier));
}
ALIVE_EXPORT int      ffi_fsm_update(alive::EngagementFsm* f, float z, uint32_t now_ms) {
    return f->Update(z, now_ms) ? 1 : 0;
}
ALIVE_EXPORT uint8_t  ffi_fsm_tier(const alive::EngagementFsm* f) {
    return static_cast<uint8_t>(f->CurrentTier());
}
ALIVE_EXPORT float    ffi_fsm_target_duration(const alive::EngagementFsm* f) {
    return f->TargetDurationSeconds();
}
ALIVE_EXPORT uint32_t ffi_fsm_transitions(const alive::EngagementFsm* f) {
    return f->TransitionCount();
}

ALIVE_EXPORT alive::HapticDispatcher* ffi_hdisp_new(uint32_t dedup_ms, size_t max_pending) {
    alive::HapticDispatcherConfig cfg{};
    cfg.dedup_window_ms = dedup_ms;
    cfg.max_pending     = max_pending;
    return new alive::HapticDispatcher(cfg);
}
ALIVE_EXPORT void ffi_hdisp_free(alive::HapticDispatcher* d) { delete d; }
ALIVE_EXPORT int  ffi_hdisp_submit(alive::HapticDispatcher* d,
                                   uint32_t event_id, uint32_t intensity,
                                   uint32_t duration_ms, uint8_t priority,
                                   uint32_t now_ms) {
    alive::HapticRequest req{event_id, intensity, duration_ms, priority};
    return d->Submit(req, now_ms) ? 1 : 0;
}
ALIVE_EXPORT int  ffi_hdisp_poll(alive::HapticDispatcher* d, uint32_t now_ms,
                                 ffi_haptic_cmd_t* out_cmd, uint8_t* out_prio,
                                 uint32_t* out_dispatched_ms) {
    alive::HapticDispatchRecord rec{};
    if (!d->PollDispatch(now_ms, rec)) return 0;
    out_cmd->event_id    = rec.request.event_id;
    out_cmd->intensity   = rec.request.intensity;
    out_cmd->duration_ms = rec.request.duration_ms;
    *out_prio            = rec.request.priority;
    *out_dispatched_ms   = rec.dispatched_ms;
    return 1;
}
ALIVE_EXPORT void ffi_hdisp_record_ack(alive::HapticDispatcher* d, uint32_t disp_ms, uint32_t ack_ms) {
    d->RecordAck(disp_ms, ack_ms);
}
ALIVE_EXPORT void ffi_hdisp_stats(const alive::HapticDispatcher* d,
                                  size_t* pending, uint32_t* dispatched,
                                  uint32_t* deduped, uint32_t* preempted,
                                  uint32_t* last_rtt, uint32_t* max_rtt) {
    *pending    = d->PendingCount();
    *dispatched = d->DispatchedCount();
    *deduped    = d->DeduplicatedCount();
    *preempted  = d->PreemptedCount();
    *last_rtt   = d->LastRttMs();
    *max_rtt    = d->MaxRttMs();
}
