#include "space3d_dsp.h"

#include <math.h>
#include <string.h>

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kSqrt2 = 1.41421356237309504880f;

float biquadOmega(float rate, float frequency) {
  const float maxFreq = rate * 0.45f;
  const float clamped = (frequency < maxFreq) ? frequency : maxFreq;
  return 2.0f * kPi * clamped / rate;
}

float sanitize(float v) {
  return isfinite(v) ? v : 0.0f;
}

}  // namespace

Space3DProcessor::Biquad Space3DProcessor::Biquad::highShelf(float rate, float freqHz, float db) {
  const float a = powf(10.0f, db / 40.0f);
  const float w = biquadOmega(rate, freqHz);
  const float c = cosf(w);
  const float alpha = sinf(w) * 0.5f * kSqrt2;
  const float t = 2.0f * sqrtf(a) * alpha;
  const float a0 = (a + 1.0f) - (a - 1.0f) * c + t;

  Biquad q{};
  q.b[0] = a * ((a + 1.0f) + (a - 1.0f) * c + t) / a0;
  q.b[1] = -2.0f * a * ((a - 1.0f) + (a + 1.0f) * c) / a0;
  q.b[2] = a * ((a + 1.0f) + (a - 1.0f) * c - t) / a0;
  q.a[0] = 2.0f * ((a - 1.0f) - (a + 1.0f) * c) / a0;
  q.a[1] = ((a + 1.0f) - (a - 1.0f) * c - t) / a0;
  return q;
}

Space3DProcessor::Biquad Space3DProcessor::Biquad::peaking(float rate, float freqHz, float qVal,
                                                           float db) {
  const float a = powf(10.0f, db / 40.0f);
  const float w = biquadOmega(rate, freqHz);
  const float c = cosf(w);
  const float alpha = sinf(w) / (2.0f * qVal);
  const float a0 = 1.0f + alpha / a;

  Biquad q{};
  q.b[0] = (1.0f + alpha * a) / a0;
  q.b[1] = -2.0f * c / a0;
  q.b[2] = (1.0f - alpha * a) / a0;
  q.a[0] = -2.0f * c / a0;
  q.a[1] = (1.0f - alpha / a) / a0;
  return q;
}

void Space3DProcessor::Biquad::reset() {
  z[0][0] = 0.0f;
  z[0][1] = 0.0f;
  z[1][0] = 0.0f;
  z[1][1] = 0.0f;
}

void Space3DProcessor::Biquad::process(float& l, float& r) {
  const float yL = b[0] * l + z[0][0];
  z[0][0] = b[1] * l - a[0] * yL + z[0][1];
  z[0][1] = b[2] * l - a[1] * yL;
  l = yL;

  const float yR = b[0] * r + z[1][0];
  z[1][0] = b[1] * r - a[0] * yR + z[1][1];
  z[1][1] = b[2] * r - a[1] * yR;
  r = yR;
}

Space3DProcessor::Compressor Space3DProcessor::Compressor::create(float rate, float thresholdDb,
                                                                  float ratio, float attackMs,
                                                                  float releaseMs,
                                                                  float makeupDb) {
  Compressor c{};
  c.threshold = powf(10.0f, thresholdDb / 20.0f);
  c.ratioExp = 1.0f - 1.0f / ratio;
  c.attack = 1.0f - expf(-1.0f / (rate * attackMs / 1000.0f));
  c.release = 1.0f - expf(-1.0f / (rate * releaseMs / 1000.0f));
  c.makeup = powf(10.0f, makeupDb / 20.0f);
  c.envelope = 0.0f;
  return c;
}

void Space3DProcessor::Compressor::reset() {
  envelope = 0.0f;
}

void Space3DProcessor::Compressor::process(float& l, float& r) {
  const float absL = fabsf(l);
  const float absR = fabsf(r);
  const float peak = (absL > absR) ? absL : absR;
  const float coeff = (peak > envelope) ? attack : release;
  envelope += coeff * (peak - envelope);
  const float env = (envelope > 1e-6f) ? envelope : 1e-6f;
  const float gain = (env > threshold) ? powf(threshold / env, ratioExp) : 1.0f;
  const float scale = gain * makeup;
  l *= scale;
  r *= scale;
}

Space3DProcessor::Space3DProcessor(float sampleRate) : sampleRate_(sampleRate) {
  // Exact Space3D parameters ported from termune/src/effects.rs
  eq_[0] = Biquad::highShelf(sampleRate_, 632.0f, 3.18f);
  eq_[1] = Biquad::peaking(sampleRate_, 224.0f, 1.47f, -0.86f);
  eq_[2] = Biquad::peaking(sampleRate_, 64.0f, 0.23f, 5.0f);
  eq_[3] = Biquad::peaking(sampleRate_, 9930.0f, 0.21f, 3.22f);

  size_t computedDelay = static_cast<size_t>(lroundf(sampleRate_ * 0.024f));
  if (computedDelay < 1) computedDelay = 1;
  if (computedDelay > kDelaySamples44k1) computedDelay = kDelaySamples44k1;
  delayLen_ = computedDelay;

  compressor_ = Compressor::create(sampleRate_, -6.03f, 5.92f, 165.0f, 423.0f, 0.0f);
  limiterRelease_ = 1.0f - expf(-1.0f / (sampleRate_ * 0.06f));
  edgeStep_ = 1.0f / (sampleRate_ * 0.005f);

  reset(AudioEffect::Space3D);
}

void Space3DProcessor::resetSpace3DState() {
  for (size_t i = 0; i < 4; ++i) {
    eq_[i].reset();
  }
  memset(rightDelayBuf_, 0, sizeof(rightDelayBuf_));
  delayPos_ = 0;
  compressor_.reset();
}

void Space3DProcessor::reset(AudioEffect effect) {
  effect_ = effect;
  resetSpace3DState();
  memset(recentL_, 0, sizeof(recentL_));
  memset(recentR_, 0, sizeof(recentR_));
  recentPos_ = 0;
  recentCount_ = 0;
  limiter_ = 1.0f;
  edgeMix_ = 0.0f;
  edgeFromL_ = edgeLastL_;
  edgeFromR_ = edgeLastR_;
}

void Space3DProcessor::setEffect(AudioEffect effect) {
  if (effect == effect_) {
    return;
  }

  edgeMix_ = 0.0f;
  edgeFromL_ = edgeLastL_;
  edgeFromR_ = edgeLastR_;

  if (effect_ == AudioEffect::Space3D) {
    resetSpace3DState();
  }

  effect_ = effect;

  // Pre-warm Space3D delay and filter history from recent dry samples to prevent right-ear dropout.
  if (effect_ == AudioEffect::Space3D && recentCount_ > 0) {
    const size_t start = (recentCount_ == delayLen_) ? recentPos_ : 0;
    for (size_t i = 0; i < recentCount_; ++i) {
      const size_t idx = (start + i) % delayLen_;
      float dummyL = 0.0f;
      float dummyR = 0.0f;
      processSpace3DCore(recentL_[idx], recentR_[idx], dummyL, dummyR);
    }
  }
}

void Space3DProcessor::pushRecent(float l, float r) {
  recentL_[recentPos_] = l;
  recentR_[recentPos_] = r;
  recentPos_ = (recentPos_ + 1U) % delayLen_;
  if (recentCount_ < delayLen_) {
    ++recentCount_;
  }
}

void Space3DProcessor::processSpace3DCore(float inL, float inR, float& outL, float& outR) {
  float l = inL * 1.468f;
  float r = inR * 1.468f;

  for (size_t i = 0; i < 4; ++i) {
    eq_[i].process(l, r);
  }

  const float delayedR = rightDelayBuf_[delayPos_];
  rightDelayBuf_[delayPos_] = r;
  delayPos_ = (delayPos_ + 1U) % delayLen_;
  r = delayedR;

  compressor_.process(l, r);

  outL = l;
  outR = r;
}

void Space3DProcessor::processFrame(float inL, float inR, float gain, float& outL, float& outR) {
  const float cleanL = sanitize(inL);
  const float cleanR = sanitize(inR);
  pushRecent(cleanL, cleanR);

  float procL = cleanL;
  float procR = cleanR;
  if (effect_ == AudioEffect::Space3D) {
    processSpace3DCore(cleanL, cleanR, procL, procR);
  }

  procL *= gain;
  procR *= gain;

  const float absL = fabsf(procL);
  const float absR = fabsf(procR);
  const float peak = (absL > absR) ? absL : absR;
  const float limTarget = (peak > 0.98f) ? (0.98f / peak) : 1.0f;
  if (limTarget < limiter_) {
    limiter_ = limTarget;
  } else {
    limiter_ += limiterRelease_ * (limTarget - limiter_);
  }

  procL *= limiter_;
  procR *= limiter_;

  if (edgeMix_ < 1.0f) {
    edgeMix_ += edgeStep_;
    if (edgeMix_ > 1.0f) {
      edgeMix_ = 1.0f;
    }
    const float invMix = 1.0f - edgeMix_;
    procL = procL * edgeMix_ + edgeFromL_ * invMix;
    procR = procR * edgeMix_ + edgeFromR_ * invMix;
  }

  edgeLastL_ = procL;
  edgeLastR_ = procR;
  outL = procL;
  outR = procR;
}
