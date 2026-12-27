// Standalone test of the exact fixed-step code used by UE. No renderer or board.
#include "Core/AliveInput.h"
#include "Core/AliveRunner.h"
#include <cassert>
#include <cstdio>
#include <limits>

int main() {
    using namespace alive;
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
