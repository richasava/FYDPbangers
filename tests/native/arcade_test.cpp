// Standalone test of the exact fixed-step code used by UE. No renderer or board.
#include "Core/AliveInput.h"
#include "Core/AliveObjectives.h"
#include "Core/AliveRunner.h"
#include <cassert>
#include <cstdio>
#include <limits>

// Same input trace in all three runs. Only conductance and its validity differ.
static void CompareShieldResponse() {
    using namespace alive;
    Runner runners[3];
    AdaptiveInput policies[3];
    KeyboardDevice devices[3];
    for (auto& policy : policies) policy.Reset(true);
    for (int i=0; i<830; ++i) {
        for (int mode=0; mode<3; ++mode) {
            Controls keys;
            keys.skin = i >= 220 && mode != 0;
            keys.roll = i >= 620 && i < 660;
            const bool fresh = devices[mode].Step(keys);
            assert(fresh);
            auto f = devices[mode].frame;
            if (mode == 2 && i >= 220) f.gsr_valid = false;
            auto& policy = policies[mode];
            policy.Receive(f, f.timestamp_ms);
            const auto& base = policy.calibration.GsrBaseline();
            if (i >= 220) assert(base.valid);
            auto& r = runners[mode];
            r.Step(f.imu_roll, f.imu_pitch, f.gsr_conductance - float(base.mean), f.gsr_valid && base.valid);
            assert(r.x == runners[0].x && r.vx == runners[0].vx && r.y == runners[0].y);
        }
        if (i == 619) {
            assert(runners[1].shield > .84f && runners[0].shield < .22f);
            assert(runners[0].shield == runners[2].shield);
            std::printf("At 6.2s: shield at rest %.1f%%, raised GSR %.1f%%, missing GSR %.1f%%\n",
                100*runners[0].shield,100*runners[1].shield,100*runners[2].shield);
        }
    }
    assert(runners[0].x > Runner::Hazards[0] && runners[0].x < Runner::Hazards[1]);
    assert(runners[0].health == 80 && runners[1].health == 100 && runners[2].health == 80);
    std::printf("At 8.3s: same position %.1f, HP at rest %d, raised GSR %d, missing GSR %d\n",
        runners[0].x,runners[0].health,runners[1].health,runners[2].health);
}

static void CheckDialAndBasin() {
    using namespace alive;
    BasinScore score;
    score.Step(2.,true);
    score.Step(7.,false);
    assert(score.seconds == 2. && !score.Complete());
    score.Step(2.9,true);
    assert(!score.Complete());
    score.Step(.2,true);
    assert(score.Complete() && score.Fraction() == 1.f);
    for (float angle : {8.f, 10.f, 15.f, 19.5f, 22.f}) {
        DefusalDial dial;
        for (int j=0; j<125; ++j) assert(dial.Step(angle,.01f));
        assert(dial.held > 1.2f);
        const float earned = dial.held;
        assert(!dial.Step(22.3f,.1f) && dial.held==earned);
        assert(dial.Step(21.9f,.01f) && dial.held>earned);
        assert(!dial.Step(7.5f,.1f) && !dial.Step(7.5f,.1f) && dial.held==0.f);
        dial.Step(angle,.1f);
        assert(!dial.Step(-14.f,.01f) && dial.held==0.f);
    }
    for (float start : {-179.f, -10.f, 0.f, 175.f}) {
        for (bool fine : {false, true}) {
            KeyboardDevice device;
            device.Step({});
            device.frame.imu_yaw = start;
            device.positiveYawStop = std::remainder(start+DefusalDial::Center,360.f);
            Controls turn;
            turn.yaw = 1;
            turn.fine = fine;
            for (int i=0; i<230; ++i) device.Step(turn);
            assert(DefusalDial::Contains(std::remainder(device.frame.imu_yaw - start,360.f)));
            turn.yaw = -1;
            for (int i=0; i<100; ++i) device.Step(turn);
            assert(!DefusalDial::Contains(std::remainder(device.frame.imu_yaw - start,360.f)));
            device.positiveYawStop.reset();
            turn.yaw = 1;
            for (int i=0; i<210; ++i) device.Step(turn);
            assert(std::remainder(device.frame.imu_yaw - start,360.f) > DefusalDial::High);
        }
    }
    std::puts("PASS: cumulative basin time, dial edges, jitter, overshoot and yaw wrap");
}

int main() {
    CheckDialAndBasin();
    CompareShieldResponse();
    using namespace alive;
    FrameOrder order;
    assert(order.Accept(0xfffffffeu, 0., .35));
    assert(order.Accept(0u, .01, .35)); // Counter wrap with one lost sample
    assert(!order.Accept(0u, .12, .35));
    assert(!order.Accept(0xffffffffu, .20, .35));
    assert(order.Accept(124u, .25, .35));
    assert(!order.Accept(124u, .75, .35));
    assert(order.Accept(1u, .76, .35)); // Reboot after timeout
    assert(ValidPose(50, -62, 7200));
    assert(!ValidPose(500, 0, 0));
    assert(!ValidPose(1, 0, std::numeric_limits<float>::infinity()));
    assert(Runner::Axis(3.f) == 0.f);
    assert(Runner::Axis(15.f) == 1.f);
    assert(Runner::Axis(-10000.f) == -1.f);
    assert(Runner::Axis(std::numeric_limits<float>::quiet_NaN()) == 0.f);

    Runner win, lose, boosted, plain;
    for (int i=0; i<3000; ++i) {
        bool jump = false;
        for (int h : Runner::Hazards)
            if (h-win.x > 32 && h-win.x <= 34) jump = true;
        win.Step(75, jump ? 10.f : 0.f, 0, false);
        lose.Step(15, 0, 0, false);
        assert(std::abs(win.vx) <= Runner::SpeedLimit);
        if (i < 550) {
            boosted.Step(0, 0, .35f, true);
            plain.Step(0, 0, .35f, false);
        }
    }
    assert(win.Done() && win.health == 100 && win.shards == 11);
    assert(lose.Done() && lose.health == 0);
    assert(boosted.shield == 1.f && plain.shield < .2f);

    KeyboardDevice device;
    KeyboardDevice fine;
    fine.Step({});
    Controls gentle;
    gentle.fine = true;
    gentle.roll = 1;
    gentle.pitch = -1;
    gentle.yaw = 1;
    for (int i=0; i<10; ++i) fine.Step(gentle);
    assert(std::abs(fine.frame.imu_roll - 1.125f) < .001f);
    assert(std::abs(fine.frame.imu_pitch + 1.125f) < .001f);
    assert(std::abs(fine.frame.imu_yaw - 1.5f) < .001f);
    AdaptiveInput policy;
    policy.Reset(true);
    int pauses = 0;
    for (int i=0; i<60000; ++i) {
        const int t = i%1000;
        Controls keys;
        if (t>=250 && t<950) {
            keys.roll = t%2 ? -1 : 1;
            keys.pitch = 1;
            keys.yaw = 1;
            keys.skin = true;
        }
        keys.drop = t>=800 && t<900;
        const bool fresh = device.Step(keys);
        assert(fresh == (t<800 || t>=950));
        if (!fresh) {
            policy.Invalidate();
            ++pauses;
            assert(!policy.available && !device.frame.imu_valid);
            continue;
        }
        const auto& f = device.frame;
        policy.Receive(f, f.timestamp_ms);
        assert(std::hypot(f.imu_roll,f.imu_pitch) <= 25.001f);
        assert(std::abs(f.imu_yaw) <= 180.f);
        if (t==700) assert(policy.available && policy.load > 0);
        if (t==950) assert(f.imu_roll == 0 && f.imu_yaw == 0 && policy.load == 0);
    }
    assert(pauses == 9000);
    device.biometrics = false;
    device.Step({});
    policy.Receive(device.frame,device.frame.timestamp_ms);
    assert(!policy.available && !policy.load);
    std::puts("PASS: 60000 ticks, 60 reconnects, 11 shards, win/loss, GSR and motion bounds");
}
