#pragma once

#include <stddef.h>
#include <stdint.h>

struct LrcLine {
  uint32_t timeMs;
  char* text;
};

class LrcLyrics {
 public:
  LrcLyrics() = default;
  ~LrcLyrics();

  // Loads matching .lrc (or .LRC) for the given audio file path on SD card
  bool loadForAudioPath(const char* audioPath);
  void clear();

  bool hasLyrics() const { return lineCount_ > 0; }
  uint16_t lineCount() const { return lineCount_; }
  const char* lineText(int32_t index) const;
  int32_t findActiveLine(uint32_t positionMs) const;

 private:
  bool appendLine(uint32_t timeMs, const char* text, size_t textLen);
  void parseLine(const char* rawLine);
  void sortLines();

  static constexpr uint16_t kMaxLines = 512;

  LrcLine* lines_ = nullptr;
  uint16_t lineCount_ = 0;
  uint16_t lineCapacity_ = 0;
  int32_t offsetMs_ = 0;
};
