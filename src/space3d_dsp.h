#pragma once

#include <stddef.h>
#include <stdint.h>

enum class AudioEffect : uint8_t {
  Original,
  Space3D,
};

class Space3DProcessor {
 public:
  // 24 ms delay at 44100 Hz = round(44100 * 0.024) = 1058 frames
  static constexpr size_t kDelaySamples44k1 = 1058;

  explicit Space3DProcessor(float sampleRate = 44100.0f);

  void reset(AudioEffect effect);
  void setEffect(AudioEffect effect);
  AudioEffect effect() const { return effect_; }
  size_t delaySamples() const { return delayLen_; }

  // Process one stereo frame in [-1.0, 1.0], apply gain, and run the 0.98 peak limiter.
  void processFrame(float inL, float inR, float gain, float& outL, float& outR);

 private:
  struct Biquad {
    float b[3]{1.0f, 0.0f, 0.0f};
    float a[2]{0.0f, 0.0f};
    float z[2][2]{};

    static Biquad highShelf(float rate, float freqHz, float db);
    static Biquad peaking(float rate, float freqHz, float q, float db);
    void reset();
    void process(float& l, float& r);
  };

  struct Compressor {
    float threshold = 1.0f;
    float ratioExp = 0.0f;
    float attack = 0.0f;
    float release = 0.0f;
    float makeup = 1.0f;
    float envelope = 0.0f;

    static Compressor create(float rate, float thresholdDb, float ratio,
                             float attackMs, float releaseMs, float makeupDb);
    void reset();
    void process(float& l, float& r);
  };

  void resetSpace3DState();
  void processSpace3DCore(float inL, float inR, float& outL, float& outR);
  void pushRecent(float l, float r);

  float sampleRate_ = 44100.0f;
  AudioEffect effect_ = AudioEffect::Space3D;

  Biquad eq_[4]{};
  float rightDelayBuf_[kDelaySamples44k1]{};
  size_t delayLen_ = kDelaySamples44k1;
  size_t delayPos_ = 0;
  Compressor compressor_{};

  // Ring buffer of recent dry frames used to pre-warm Space3D on live A/B toggle.
  float recentL_[kDelaySamples44k1]{};
  float recentR_[kDelaySamples44k1]{};
  size_t recentPos_ = 0;
  size_t recentCount_ = 0;

  // 5 ms smooth edge crossfade on effect switches and resets.
  float edgeLastL_ = 0.0f;
  float edgeLastR_ = 0.0f;
  float edgeFromL_ = 0.0f;
  float edgeFromR_ = 0.0f;
  float edgeMix_ = 1.0f;
  float edgeStep_ = 0.0f;

  // 0.98 peak limiter with 60 ms release (matches termune Processor).
  float limiter_ = 1.0f;
  float limiterRelease_ = 0.0f;
};
