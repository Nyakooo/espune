#include "lrc_parser.h"

#include <Arduino.h>
#include <SD.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "gbk_table.h"

namespace {

void appendUtf8Char(String& out, uint32_t cp) {
  if (cp == 0) return;
  if (cp < 0x80U) {
    out += static_cast<char>(cp);
  } else if (cp < 0x800U) {
    out += static_cast<char>(0xC0U | (cp >> 6));
    out += static_cast<char>(0x80U | (cp & 0x3FU));
  } else if (cp < 0x10000U) {
    out += static_cast<char>(0xE0U | (cp >> 12));
    out += static_cast<char>(0x80U | ((cp >> 6) & 0x3FU));
    out += static_cast<char>(0x80U | (cp & 0x3FU));
  } else if (cp <= 0x10FFFFU) {
    out += static_cast<char>(0xF0U | (cp >> 18));
    out += static_cast<char>(0x80U | ((cp >> 12) & 0x3FU));
    out += static_cast<char>(0x80U | ((cp >> 6) & 0x3FU));
    out += static_cast<char>(0x80U | (cp & 0x3FU));
  }
}

bool isValidUtf8Buffer(const uint8_t* data, size_t len) {
  size_t i = 0;
  while (i < len) {
    const uint8_t c = data[i];
    if (c < 0x80U) {
      ++i;
    } else if ((c & 0xE0U) == 0xC0U) {
      if (i + 1 >= len || (data[i + 1] & 0xC0U) != 0x80U || c < 0xC2U) return false;
      i += 2;
    } else if ((c & 0xF0U) == 0xE0U) {
      if (i + 2 >= len || (data[i + 1] & 0xC0U) != 0x80U || (data[i + 2] & 0xC0U) != 0x80U) return false;
      i += 3;
    } else if ((c & 0xF8U) == 0xF0U) {
      if (i + 3 >= len || (data[i + 1] & 0xC0U) != 0x80U ||
          (data[i + 2] & 0xC0U) != 0x80U || (data[i + 3] & 0xC0U) != 0x80U) return false;
      i += 4;
    } else {
      return false;
    }
  }
  return true;
}

String decodeLrcToUtf8(const uint8_t* raw, size_t len, const char** outEncName) {
  String utf8;
  if (raw == nullptr || len == 0) {
    if (outEncName) *outEncName = "EMPTY";
    return utf8;
  }

  // 1) UTF-16 LE BOM (FF FE)
  if (len >= 2 && raw[0] == 0xFF && raw[1] == 0xFE) {
    if (outEncName) *outEncName = "UTF-16LE";
    utf8.reserve(len);
    for (size_t i = 2; i + 1 < len; i += 2) {
      const uint16_t u = static_cast<uint16_t>(raw[i]) | (static_cast<uint16_t>(raw[i + 1]) << 8);
      appendUtf8Char(utf8, u);
    }
    return utf8;
  }

  // 2) UTF-16 BE BOM (FE FF)
  if (len >= 2 && raw[0] == 0xFE && raw[1] == 0xFF) {
    if (outEncName) *outEncName = "UTF-16BE";
    utf8.reserve(len);
    for (size_t i = 2; i + 1 < len; i += 2) {
      const uint16_t u = (static_cast<uint16_t>(raw[i]) << 8) | static_cast<uint16_t>(raw[i + 1]);
      appendUtf8Char(utf8, u);
    }
    return utf8;
  }

  // 3) UTF-8 BOM (EF BB BF) or valid UTF-8
  size_t start = 0;
  bool hasUtf8Bom = (len >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF);
  if (hasUtf8Bom) start = 3;

  if (hasUtf8Bom || isValidUtf8Buffer(raw + start, len - start)) {
    if (outEncName) *outEncName = hasUtf8Bom ? "UTF-8-BOM" : "UTF-8";
    utf8.reserve(len - start + 1U);
    utf8.concat(reinterpret_cast<const char*>(raw + start), len - start);
    return utf8;
  }

  // 4) Fallback: GBK / GB2312 / CP936 -> UTF-8
  if (outEncName) *outEncName = "GBK";
  utf8.reserve((len * 3U) / 2U + 16U);
  for (size_t i = 0; i < len;) {
    const uint8_t b0 = raw[i];
    if (b0 < 0x80U) {
      utf8 += static_cast<char>(b0);
      ++i;
    } else if (i + 1 < len && b0 >= 0x81U && b0 <= 0xFEU && raw[i + 1] >= 0x40U && raw[i + 1] <= 0xFEU) {
      const uint16_t u = gbkToUnicode(b0, raw[i + 1]);
      appendUtf8Char(utf8, u);
      i += 2;
    } else {
      ++i;
    }
  }
  return utf8;
}

int compareLrcLines(const void* a, const void* b) {
  const auto* la = static_cast<const LrcLine*>(a);
  const auto* lb = static_cast<const LrcLine*>(b);
  if (la->timeMs < lb->timeMs) return -1;
  if (la->timeMs > lb->timeMs) return 1;
  return 0;
}

bool parseTimestamp(const char* s, size_t len, uint32_t* outMs) {
  // Expected: mm:ss or mm:ss.xx or mm:ss.xxx
  if (len < 4) return false;
  size_t i = 0;
  if (!isdigit(static_cast<unsigned char>(s[i]))) return false;
  uint32_t mins = 0;
  while (i < len && isdigit(static_cast<unsigned char>(s[i]))) {
    mins = mins * 10U + static_cast<uint32_t>(s[i] - '0');
    ++i;
  }
  if (i >= len || s[i] != ':') return false;
  ++i;
  if (i >= len || !isdigit(static_cast<unsigned char>(s[i]))) return false;
  uint32_t secs = 0;
  while (i < len && isdigit(static_cast<unsigned char>(s[i]))) {
    secs = secs * 10U + static_cast<uint32_t>(s[i] - '0');
    ++i;
  }
  uint32_t ms = 0;
  if (i < len && (s[i] == '.' || s[i] == ':')) {
    ++i;
    uint32_t frac = 0;
    uint32_t digits = 0;
    while (i < len && isdigit(static_cast<unsigned char>(s[i]))) {
      if (digits < 3U) {
        frac = frac * 10U + static_cast<uint32_t>(s[i] - '0');
        ++digits;
      }
      ++i;
    }
    if (digits == 1U) ms = frac * 100U;
    else if (digits == 2U) ms = frac * 10U;
    else ms = frac;
  }
  if (i != len) return false;
  *outMs = mins * 60000U + secs * 1000U + ms;
  return true;
}

}  // namespace

LrcLyrics::~LrcLyrics() {
  clear();
}

void LrcLyrics::clear() {
  if (lines_ != nullptr) {
    for (uint16_t i = 0; i < lineCount_; ++i) {
      free(lines_[i].text);
    }
    free(lines_);
    lines_ = nullptr;
  }
  lineCount_ = 0;
  lineCapacity_ = 0;
  offsetMs_ = 0;
}

bool LrcLyrics::appendLine(uint32_t timeMs, const char* text, size_t textLen) {
  if (lineCount_ >= kMaxLines) return false;
  if (lineCount_ >= lineCapacity_) {
    uint16_t nextCap = (lineCapacity_ == 0) ? 64U : static_cast<uint16_t>(lineCapacity_ * 2U);
    if (nextCap > kMaxLines) nextCap = kMaxLines;
    LrcLine* nextBuf = static_cast<LrcLine*>(malloc(sizeof(LrcLine) * nextCap));
    if (nextBuf == nullptr) return false;
    if (lines_ != nullptr && lineCount_ > 0) {
      memcpy(nextBuf, lines_, sizeof(LrcLine) * lineCount_);
      free(lines_);
    }
    lines_ = nextBuf;
    lineCapacity_ = nextCap;
  }

  char* copy = static_cast<char*>(malloc(textLen + 1U));
  if (copy == nullptr) return false;
  if (textLen > 0) {
    memcpy(copy, text, textLen);
  }
  copy[textLen] = '\0';

  lines_[lineCount_].timeMs = timeMs;
  lines_[lineCount_].text = copy;
  ++lineCount_;
  return true;
}

void LrcLyrics::parseLine(const char* rawLine) {
  if (rawLine == nullptr) return;
  const char* p = rawLine;

  // Strip UTF-8 BOM if present at start of file
  if (static_cast<uint8_t>(p[0]) == 0xEF &&
      static_cast<uint8_t>(p[1]) == 0xBB &&
      static_cast<uint8_t>(p[2]) == 0xBF) {
    p += 3;
  }

  while (*p == ' ' || *p == '\t') ++p;
  if (*p != '[') return;

  // Collect all [mm:ss.xx] tags on this line (handles multi-timestamp chorus lines)
  uint32_t stamps[12];
  uint8_t stampCount = 0;

  while (*p == '[') {
    const char* close = strchr(p + 1, ']');
    if (close == nullptr) break;
    const size_t tagLen = static_cast<size_t>(close - (p + 1));

    // Check [offset:+/-ms]
    if (tagLen > 7 && strncasecmp(p + 1, "offset:", 7) == 0) {
      offsetMs_ = atoi(p + 8);
      return;
    }

    uint32_t ts = 0;
    if (parseTimestamp(p + 1, tagLen, &ts)) {
      if (stampCount < 12U) {
        stamps[stampCount++] = ts;
      }
      p = close + 1;
    } else {
      // Metadata tag like [ti:...], [ar:...], skip line
      return;
    }
  }

  if (stampCount == 0) return;

  // Trim leading/trailing whitespace & CR/LF from lyric text
  while (*p == ' ' || *p == '\t') ++p;
  size_t textLen = strlen(p);
  while (textLen > 0 &&
         (p[textLen - 1] == '\r' || p[textLen - 1] == '\n' ||
          p[textLen - 1] == ' ' || p[textLen - 1] == '\t')) {
    --textLen;
  }

  // Skip completely empty timestamp lines unless we want instrumental breaks
  if (textLen == 0) return;

  for (uint8_t i = 0; i < stampCount; ++i) {
    int64_t adjusted = static_cast<int64_t>(stamps[i]) + static_cast<int64_t>(offsetMs_);
    if (adjusted < 0) adjusted = 0;
    appendLine(static_cast<uint32_t>(adjusted), p, textLen);
  }
}

void LrcLyrics::sortLines() {
  if (lines_ != nullptr && lineCount_ > 1) {
    qsort(lines_, lineCount_, sizeof(LrcLine), compareLrcLines);
  }
}

bool LrcLyrics::loadForAudioPath(const char* audioPath) {
  clear();
  if (audioPath == nullptr || audioPath[0] == '\0') {
    return false;
  }

  const char* dot = strrchr(audioPath, '.');
  const size_t prefixLen = (dot != nullptr) ? static_cast<size_t>(dot - audioPath) : strlen(audioPath);

  String lrcPath;
  lrcPath.reserve(prefixLen + 5U);
  lrcPath.concat(audioPath, prefixLen);
  lrcPath += ".lrc";

  File f = SD.open(lrcPath.c_str(), FILE_READ);
  if (!f) {
    // Try uppercase .LRC fallback
    lrcPath.remove(prefixLen);
    lrcPath += ".LRC";
    f = SD.open(lrcPath.c_str(), FILE_READ);
    if (!f) {
      return false;
    }
  }

  const size_t rawSize = static_cast<size_t>(f.size());
  const size_t readLen = (rawSize > 65536U) ? 65536U : rawSize;
  uint8_t* rawBuf = nullptr;
  if (readLen > 0) {
    rawBuf = static_cast<uint8_t*>(psramFound() ? ps_malloc(readLen) : malloc(readLen));
  }
  if (rawBuf == nullptr) {
    f.close();
    return false;
  }
  const size_t got = f.read(rawBuf, readLen);
  f.close();

  const char* encName = "UNKNOWN";
  String utf8Text = decodeLrcToUtf8(rawBuf, got, &encName);
  free(rawBuf);

  const char* p = utf8Text.c_str();
  const char* end = p + utf8Text.length();
  char lineBuf[256];
  size_t pos = 0;
  while (p < end) {
    const char ch = *p++;
    if (ch == '\n') {
      lineBuf[pos] = '\0';
      parseLine(lineBuf);
      pos = 0;
    } else if (ch != '\r') {
      if (pos < sizeof(lineBuf) - 1U) {
        lineBuf[pos++] = ch;
      }
    }
  }
  if (pos > 0) {
    lineBuf[pos] = '\0';
    parseLine(lineBuf);
  }

  sortLines();
  Serial.printf("[LRC] Loaded %s (enc=%s, %u lines)\n",
                lrcPath.c_str(), encName, static_cast<unsigned>(lineCount_));
  return lineCount_ > 0;
}

const char* LrcLyrics::lineText(int32_t index) const {
  if (lines_ == nullptr || index < 0 || index >= static_cast<int32_t>(lineCount_)) {
    return "";
  }
  return (lines_[index].text != nullptr) ? lines_[index].text : "";
}

int32_t LrcLyrics::findActiveLine(uint32_t positionMs) const {
  if (lines_ == nullptr || lineCount_ == 0) {
    return -1;
  }
  if (positionMs < lines_[0].timeMs) {
    return -1;
  }

  // Binary search for the last line with timeMs <= positionMs
  int32_t lo = 0;
  int32_t hi = static_cast<int32_t>(lineCount_) - 1;
  int32_t ans = 0;
  while (lo <= hi) {
    const int32_t mid = lo + (hi - lo) / 2;
    if (lines_[mid].timeMs <= positionMs) {
      ans = mid;
      lo = mid + 1;
    } else {
      hi = mid - 1;
    }
  }
  return ans;
}
