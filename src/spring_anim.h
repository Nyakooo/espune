#pragma once

#include <math.h>
#include <stdint.h>

// Damped harmonic spring for tactile, Q-bounce ("果冻") UI animations.
struct SpringFloat {
  float value = 0.0f;
  float target = 0.0f;
  float velocity = 0.0f;
  float stiffness = 260.0f;
  float damping = 18.0f;  // Underdamped (~0.55 damping ratio) for subtle jelly overshoot

  void snap(float v) {
    value = v;
    target = v;
    velocity = 0.0f;
  }

  void setTarget(float t) { target = t; }

  void impulse(float v) { velocity += v; }

  bool isSettled(float posEps = 0.15f, float velEps = 0.5f) const {
    return fabsf(target - value) <= posEps && fabsf(velocity) <= velEps;
  }

  // Advances spring by dt seconds. Returns true if still moving.
  bool step(float dt) {
    if (dt <= 0.0f) return !isSettled();
    if (dt > 0.05f) dt = 0.05f;  // Clamp to keep spring numerically stable

    // Semi-implicit Euler with 2 substeps for crisp high-stiffness stability
    const float h = dt * 0.5f;
    for (int i = 0; i < 2; ++i) {
      const float force = (target - value) * stiffness - velocity * damping;
      velocity += force * h;
      value += velocity * h;
    }

    if (isSettled()) {
      value = target;
      velocity = 0.0f;
      return false;
    }
    return true;
  }
};
