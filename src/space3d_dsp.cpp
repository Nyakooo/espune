#include "space3d_dsp.h"

#include <Arduino.h>
#include <math.h>
#include <stdlib.h>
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

float* allocFloats(size_t count) {
  const size_t bytes = count * sizeof(float);
  // Place DSP delay lines in 8 MB OPI PSRAM so internal DRAM stays roomy for BLE + Wi-Fi + I2S DMA
  float* p = nullptr;
  if (psramFound()) {
    p = static_cast<float*>(ps_malloc(bytes));
  }
  if (p == nullptr) {
    p = static_cast<float*>(malloc(bytes));
  }
  if (p != nullptr) {
    memset(p, 0, bytes);
  }
  return p;
}

}  // namespace

const char* audioEffectNameZh(AudioEffect effect) {
  switch (effect) {
    case AudioEffect::Original:  return "原声";
    case AudioEffect::Bass:      return "醇厚低音";
    case AudioEffect::Livehouse: return "Livehouse";
    case AudioEffect::Space3D:   return "空间 3D";
    default:                     return "原声";
  }
}

const char* audioEffectNameEn(AudioEffect effect) {
  switch (effect) {
    case AudioEffect::Original:  return "ORIGINAL";
    case AudioEffect::Bass:      return "WARM BASS";
    case AudioEffect::Livehouse: return "LIVEHOUSE";
    case AudioEffect::Space3D:   return "3D SPACE";
    default:                     return "ORIGINAL";
  }
}

AudioEffect nextAudioEffect(AudioEffect current) {
  const uint8_t n = static_cast<uint8_t>(AudioEffect::Count);
  return static_cast<AudioEffect>((static_cast<uint8_t>(current) + 1U) % n);
}

AudioEffect prevAudioEffect(AudioEffect current) {
  const uint8_t n = static_cast<uint8_t>(AudioEffect::Count);
  return static_cast<AudioEffect>((static_cast<uint8_t>(current) + n - 1U) % n);
}

// --- Biquad ---

Space3DProcessor::Biquad Space3DProcessor::Biquad::lowShelf(float rate, float freqHz, float db) {
  const float a = powf(10.0f, db / 40.0f);
  const float w = biquadOmega(rate, freqHz);
  const float c = cosf(w);
  const float alpha = sinf(w) * 0.5f * kSqrt2;
  const float t = 2.0f * sqrtf(a) * alpha;
  const float a0 = (a + 1.0f) + (a - 1.0f) * c + t;

  Biquad q{};
  q.b[0] = a * ((a + 1.0f) - (a - 1.0f) * c + t) / a0;
  q.b[1] = 2.0f * a * ((a - 1.0f) - (a + 1.0f) * c) / a0;
  q.b[2] = a * ((a + 1.0f) - (a - 1.0f) * c - t) / a0;
  q.a[0] = -2.0f * ((a - 1.0f) + (a + 1.0f) * c) / a0;
  q.a[1] = ((a + 1.0f) + (a - 1.0f) * c - t) / a0;
  return q;
}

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

Space3DProcessor::Biquad Space3DProcessor::Biquad::highpass(float rate, float freqHz) {
  const float w = biquadOmega(rate, freqHz);
  const float c = cosf(w);
  const float alpha = sinf(w) / kSqrt2;
  const float a0 = 1.0f + alpha;

  Biquad q{};
  q.b[0] = (1.0f + c) * 0.5f / a0;
  q.b[1] = -(1.0f + c) / a0;
  q.b[2] = (1.0f + c) * 0.5f / a0;
  q.a[0] = -2.0f * c / a0;
  q.a[1] = (1.0f - alpha) / a0;
  return q;
}

Space3DProcessor::Biquad Space3DProcessor::Biquad::lowpass(float rate, float freqHz) {
  const float w = biquadOmega(rate, freqHz);
  const float c = cosf(w);
  const float alpha = sinf(w) / kSqrt2;
  const float a0 = 1.0f + alpha;

  Biquad q{};
  q.b[0] = (1.0f - c) * 0.5f / a0;
  q.b[1] = (1.0f - c) / a0;
  q.b[2] = (1.0f - c) * 0.5f / a0;
  q.a[0] = -2.0f * c / a0;
  q.a[1] = (1.0f - alpha) / a0;
  return q;
}

void Space3DProcessor::Biquad::reset() {
  z[0][0] = z[0][1] = z[1][0] = z[1][1] = 0.0f;
}

float Space3DProcessor::Biquad::processMono(float input) {
  const float y = b[0] * input + z[0][0];
  z[0][0] = b[1] * input - a[0] * y + z[0][1];
  z[0][1] = b[2] * input - a[1] * y;
  return y;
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

// --- DelayLine ---

bool Space3DProcessor::DelayLine::init(size_t length) {
  freeBuf();
  len = (length > 0) ? length : 1U;
  data = allocFloats(len);
  pos = 0;
  return data != nullptr;
}

void Space3DProcessor::DelayLine::freeBuf() {
  if (data != nullptr) {
    free(data);
    data = nullptr;
  }
  len = 0;
  pos = 0;
}

void Space3DProcessor::DelayLine::reset() {
  if (data != nullptr && len > 0) {
    memset(data, 0, len * sizeof(float));
  }
  pos = 0;
}

// --- Freeverb Room (Livehouse) ---

bool Space3DProcessor::Room::init(float rate, bool right, float fb) {
  static constexpr size_t kCombLens[kNumCombs] = {
      1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
  static constexpr size_t kApLens[kNumAllpasses] = {556, 441, 341, 225};

  feedback = fb;
  damp = 0.35f;
  const size_t spread = right ? 23U : 0U;

  bool ok = true;
  for (size_t i = 0; i < kNumCombs; ++i) {
    const size_t n = static_cast<size_t>(lroundf(static_cast<float>(kCombLens[i] + spread) * rate / 44100.0f));
    if (!combs[i].delay.init(n)) ok = false;
    combs[i].lowpass = 0.0f;
  }
  for (size_t i = 0; i < kNumAllpasses; ++i) {
    const size_t n = static_cast<size_t>(lroundf(static_cast<float>(kApLens[i] + spread) * rate / 44100.0f));
    if (!allpasses[i].init(n)) ok = false;
  }
  return ok;
}

void Space3DProcessor::Room::freeBufs() {
  for (size_t i = 0; i < kNumCombs; ++i) combs[i].delay.freeBuf();
  for (size_t i = 0; i < kNumAllpasses; ++i) allpasses[i].freeBuf();
}

void Space3DProcessor::Room::reset() {
  for (size_t i = 0; i < kNumCombs; ++i) {
    combs[i].delay.reset();
    combs[i].lowpass = 0.0f;
  }
  for (size_t i = 0; i < kNumAllpasses; ++i) {
    allpasses[i].reset();
  }
}

float Space3DProcessor::Room::process(float input) {
  float out = 0.0f;
  for (size_t i = 0; i < kNumCombs; ++i) {
    const float delayed = combs[i].delay.read();
    combs[i].lowpass = delayed * (1.0f - damp) + combs[i].lowpass * damp;
    combs[i].delay.write(input * 0.015f + combs[i].lowpass * feedback);
    out += delayed;
  }
  for (size_t i = 0; i < kNumAllpasses; ++i) {
    const float delayed = allpasses[i].read();
    allpasses[i].write(out + delayed * 0.5f);
    out = delayed - out;
  }
  return out;
}

// --- Compressor ---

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

// --- Space3DProcessor (Termune 4-Effect Engine) ---

Space3DProcessor::Space3DProcessor(float sampleRate) : sampleRate_(sampleRate) {
  // 1. Bass (醇厚低音): Deep +12.5dB sub-bass & punch + 280Hz mud carve + crisp vocal/air
  bassEq_[0] = Biquad::highpass(sampleRate_, 24.0f);                 // Keep 30-50Hz sub intact
  bassEq_[1] = Biquad::lowShelf(sampleRate_, 95.0f, 9.0f);           // Massive full-bodied bass foundation
  bassEq_[2] = Biquad::peaking(sampleRate_, 55.0f, 0.85f, 4.0f);     // Extra deep sub-thump (45-68Hz)
  bassEq_[3] = Biquad::peaking(sampleRate_, 280.0f, 1.3f, -3.5f);    // Narrow mud carve (protects 90-130Hz punch)
  bassEq_[4] = Biquad::peaking(sampleRate_, 3200.0f, 0.9f, 2.8f);    // Crisp vocal presence
  bassEq_[5] = Biquad::highShelf(sampleRate_, 9500.0f, 3.0f);        // Open treble air
  bassSplitLp_ = Biquad::lowpass(sampleRate_, 120.0f);               // Mono-center sub-bass (<120Hz) for punch
  bassGain_ = powf(10.0f, -3.0f / 20.0f);

  // 2. Livehouse
  liveEq_ = Biquad::lowShelf(sampleRate_, 160.0f, 1.0f);
  liveRooms_[0].init(sampleRate_, false, 0.80f);
  liveRooms_[1].init(sampleRate_, true, 0.80f);
  liveGain_ = powf(10.0f, -2.5f / 20.0f);

  // 3. Space3D (空间 3D)
  space3dEq_[0] = Biquad::highShelf(sampleRate_, 632.0f, 3.18f);
  space3dEq_[1] = Biquad::peaking(sampleRate_, 224.0f, 1.47f, -0.86f);
  space3dEq_[2] = Biquad::peaking(sampleRate_, 64.0f, 0.23f, 5.0f);
  space3dEq_[3] = Biquad::peaking(sampleRate_, 9930.0f, 0.21f, 3.22f);
  space3dDelay_.init(static_cast<size_t>(lroundf(sampleRate_ * 0.024f)));
  space3dComp_ = Compressor::create(sampleRate_, -6.03f, 5.92f, 165.0f, 423.0f, 0.0f);

  // Pre-warm dry history buffer sized for Space3D (24ms right-channel delay)
  recentCap_ = space3dDelay_.len;
  recentL_ = allocFloats(recentCap_);
  recentR_ = allocFloats(recentCap_);

  limiterRelease_ = 1.0f - expf(-1.0f / (sampleRate_ * 0.06f));
  edgeStep_ = 1.0f / (sampleRate_ * 0.005f);

  reset(AudioEffect::Space3D);
}

Space3DProcessor::~Space3DProcessor() {
  liveRooms_[0].freeBufs();
  liveRooms_[1].freeBufs();
  space3dDelay_.freeBuf();
  free(recentL_);
  free(recentR_);
}

void Space3DProcessor::resetEffectState(AudioEffect fx) {
  switch (fx) {
    case AudioEffect::Bass:
      for (auto& q : bassEq_) q.reset();
      bassSplitLp_.reset();
      break;
    case AudioEffect::Livehouse:
      liveEq_.reset();
      liveRooms_[0].reset();
      liveRooms_[1].reset();
      break;
    case AudioEffect::Space3D:
      for (auto& q : space3dEq_) q.reset();
      space3dDelay_.reset();
      space3dComp_.reset();
      break;
    default:
      break;
  }
}

void Space3DProcessor::reset(AudioEffect effect) {
  effect_ = effect;
  resetEffectState(AudioEffect::Bass);
  resetEffectState(AudioEffect::Livehouse);
  resetEffectState(AudioEffect::Space3D);

  if (recentL_ != nullptr && recentR_ != nullptr && recentCap_ > 0) {
    memset(recentL_, 0, recentCap_ * sizeof(float));
    memset(recentR_, 0, recentCap_ * sizeof(float));
  }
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

  resetEffectState(effect_);
  effect_ = effect;

  // Pre-warm Space3D from recent dry samples so switching has zero right-ear dropout
  if (effect_ == AudioEffect::Space3D &&
      recentCount_ > 0 && recentL_ != nullptr && recentR_ != nullptr) {
    const size_t start = (recentCount_ == recentCap_) ? recentPos_ : 0U;
    for (size_t i = 0; i < recentCount_; ++i) {
      const size_t idx = (start + i) % recentCap_;
      float l = recentL_[idx];
      float r = recentR_[idx];
      processSpace3DCore(l, r);
    }
  }
}

void Space3DProcessor::pushRecent(float l, float r) {
  if (recentL_ == nullptr || recentR_ == nullptr || recentCap_ == 0) return;
  recentL_[recentPos_] = l;
  recentR_[recentPos_] = r;
  recentPos_ = (recentPos_ + 1U) % recentCap_;
  if (recentCount_ < recentCap_) {
    ++recentCount_;
  }
}

void Space3DProcessor::processBass(float& l, float& r) {
  // 1. Deep sub-bass shelf + 55Hz thump + narrow 280Hz mud carve + vocal/treble lift
  for (auto& q : bassEq_) q.process(l, r);

  // 2. Phase-coherent split at 120Hz: mono-tighten sub-bass for dual-ear slam without squashing punch
  float subL = l;
  float subR = r;
  bassSplitLp_.process(subL, subR);
  const float hiL = l - subL;
  const float hiR = r - subR;

  const float subMid = (subL + subR) * 0.5f;
  const float subSide = (subL - subR) * 0.5f * 0.10f;
  // High-ceiling warm saturation: preserves full kick punch, only gently rounds extreme peaks
  subL = 1.20f * tanhf((subMid + subSide) * 0.90f);
  subR = 1.20f * tanhf((subMid - subSide) * 0.90f);

  l = (hiL + subL) * bassGain_;
  r = (hiR + subR) * bassGain_;
}

void Space3DProcessor::processLivehouse(float& l, float& r) {
  liveEq_.process(l, r);
  const float mid = (l + r) * 0.5f;
  const float side = (l - r) * 0.5f * 1.20f;
  const float sigL = mid + side;
  const float sigR = mid - side;
  l = (sigL + liveRooms_[0].process(mid) * 1.10f) * liveGain_;
  r = (sigR + liveRooms_[1].process(mid) * 1.10f) * liveGain_;
}

void Space3DProcessor::processSpace3DCore(float& l, float& r) {
  l *= 1.468f;
  r *= 1.468f;
  for (auto& q : space3dEq_) q.process(l, r);
  r = space3dDelay_.process(r);
  space3dComp_.process(l, r);
}

void Space3DProcessor::processFrame(float inL, float inR, float gain, float& outL, float& outR) {
  const float cleanL = sanitize(inL);
  const float cleanR = sanitize(inR);
  pushRecent(cleanL, cleanR);

  float procL = cleanL;
  float procR = cleanR;

  switch (effect_) {
    case AudioEffect::Bass:      processBass(procL, procR); break;
    case AudioEffect::Livehouse: processLivehouse(procL, procR); break;
    case AudioEffect::Space3D:   processSpace3DCore(procL, procR); break;
    case AudioEffect::Original:
    default:
      break;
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
