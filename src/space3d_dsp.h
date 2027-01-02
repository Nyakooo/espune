#pragma once

#include <stddef.h>
#include <stdint.h>

enum class AudioEffect : uint8_t {
  Original = 0,
  Bass,
  Livehouse,
  Space3D,
  Count
};

const char* audioEffectNameZh(AudioEffect effect);
const char* audioEffectNameEn(AudioEffect effect);
AudioEffect nextAudioEffect(AudioEffect current);
AudioEffect prevAudioEffect(AudioEffect current);

class Space3DProcessor {
 public:
  explicit Space3DProcessor(float sampleRate = 44100.0f);
  ~Space3DProcessor();

  void reset(AudioEffect effect);
  void setEffect(AudioEffect effect);
  AudioEffect effect() const { return effect_; }

  // Process one stereo frame in [-1.0, 1.0], apply gain, and run the 0.98 peak limiter.
  void processFrame(float inL, float inR, float gain, float& outL, float& outR);

 private:
  struct Biquad {
    float b[3]{1.0f, 0.0f, 0.0f};
    float a[2]{0.0f, 0.0f};
    float z[2][2]{};

    static Biquad lowShelf(float rate, float freqHz, float db);
    static Biquad highShelf(float rate, float freqHz, float db);
    static Biquad peaking(float rate, float freqHz, float q, float db);
    static Biquad highpass(float rate, float freqHz);
    static Biquad lowpass(float rate, float freqHz);
    void reset();
    float processMono(float input);
    void process(float& l, float& r);
  };

  struct DelayLine {
    float* data = nullptr;
    size_t len = 0;
    size_t pos = 0;

    bool init(size_t length);
    void freeBuf();
    void reset();
    float read() const { return (data != nullptr) ? data[pos] : 0.0f; }
    void write(float v) {
      if (data == nullptr) return;
      data[pos] = v;
      pos = (pos + 1U) % len;
    }
    float process(float input) {
      const float out = read();
      write(input);
      return out;
    }
  };

  struct Comb {
    DelayLine delay;
    float lowpass = 0.0f;
  };

  struct Room {
    static constexpr size_t kNumCombs = 8;
    static constexpr size_t kNumAllpasses = 4;

    Comb combs[kNumCombs]{};
    DelayLine allpasses[kNumAllpasses]{};
    float feedback = 0.80f;
    float damp = 0.35f;

    bool init(float rate, bool right, float fb);
    void freeBufs();
    void reset();
    float process(float input);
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

  void resetEffectState(AudioEffect fx);
  void processBass(float& l, float& r);
  void processLivehouse(float& l, float& r);
  void processSpace3DCore(float& l, float& r);
  void pushRecent(float l, float r);

  float sampleRate_ = 44100.0f;
  AudioEffect effect_ = AudioEffect::Space3D;

  // Bass preset state (deep +12dB sub-bass, 280Hz mud carve, crisp vocal/air)
  Biquad bassEq_[6]{};
  Biquad bassSplitLp_{};
  float bassGain_ = 1.0f;

  // Livehouse preset state (Freeverb stereo room)
  Biquad liveEq_{};
  Room liveRooms_[2]{};
  float liveGain_ = 1.0f;

  // Space3D preset state
  Biquad space3dEq_[4]{};
  DelayLine space3dDelay_{};
  Compressor space3dComp_{};

  // Ring buffer of recent dry frames to pre-warm Space3D on live switch
  float* recentL_ = nullptr;
  float* recentR_ = nullptr;
  size_t recentCap_ = 0;
  size_t recentPos_ = 0;
  size_t recentCount_ = 0;

  // 5 ms smooth edge crossfade on effect switches and resets
  float edgeLastL_ = 0.0f;
  float edgeLastR_ = 0.0f;
  float edgeFromL_ = 0.0f;
  float edgeFromR_ = 0.0f;
  float edgeMix_ = 1.0f;
  float edgeStep_ = 0.0f;

  // 0.98 peak limiter with 60 ms release
  float limiter_ = 1.0f;
  float limiterRelease_ = 0.0f;
};
