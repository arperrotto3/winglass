// A damped spring. Every movement in WinGlass is one of these, so it can change its mind halfway
// without a jump.
#pragma once
#include <cmath>
struct Spring {
    inline static float bounce = .4f; // 0 calm, 1 lively; .4 leaves the damping as it was written
    float x = 0, v = 0, to = 0;
    float k = 420, c = 32; // stiffness, damping
    Spring() = default;
    Spring(float at, float stiffness, float damping) : x(at), to(at), k(stiffness), c(damping) {}
    void step(float dt) {
        float d = c * (1.32f - .8f * bounce);
        // Small fixed steps stay stable even after a slow frame.
        for (float left = dt; left > 0; left -= 1 / 480.f) {
            float h = left < 1 / 480.f ? left : 1 / 480.f;
            v += (k * (to - x) - d * v) * h;
            x += v * h;
        }
        if (rest()) x = to, v = 0;
    }
    bool rest() const {
        // Large numbers are rounded more coarsely. With a fixed limit some would never quite arrive.
        float near_ = 0.001f + std::fabs(to) * 2e-5f;
        return std::fabs(to - x) < near_ && std::fabs(v) < near_ * 10;
    }
    void jump(float at) { x = to = at; v = 0; }
};
