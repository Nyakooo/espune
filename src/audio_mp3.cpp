#include "audio_mp3.h"

#include <string.h>

#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_CRC
#include "third_party/dr_flac.h"

#define STB_VORBIS_NO_PUSHDATA_API
#include "third_party/stb_vorbis.c"

namespace {

uint32_t readLe32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

uint16_t readLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t readBe32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) |
         (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) |
         static_cast<uint32_t>(p[3]);
}

uint16_t readBe16(const uint8_t* p) {
  return (static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]);
}

uint32_t readIeee80SampleRate(const uint8_t b[10]) {
  const int exp = (((b[0] & 0x7F) << 8) | b[1]) - 16383;
  uint32_t hiMant = readBe32(b + 2);
  if (exp < 0 || exp > 31) return 44100;
  return hiMant >> (31 - exp);
}

void* allocCodecBuf(size_t bytes) {
  if (psramFound()) {
    void* p = ps_malloc(bytes);
    if (p != nullptr) return p;
  }
  return malloc(bytes);
}

struct M4aStscEntry {
  uint32_t firstChunk;
  uint32_t samplesPerChunk;
};

struct M4aTrackInfo {
  bool foundAudio = false;
  uint32_t sampleRate = 44100;
  uint16_t channels = 2;
  uint32_t constantSampleSize = 0;
  uint32_t sampleCount = 0;
  uint32_t* sampleSizes = nullptr;
  uint32_t chunkCount = 0;
  uint32_t* chunkOffsets = nullptr;
  uint32_t stscCount = 0;
  M4aStscEntry* stsc = nullptr;
};

void freeM4aTrackInfo(M4aTrackInfo& t) {
  free(t.sampleSizes);
  free(t.chunkOffsets);
  free(t.stsc);
  t.sampleSizes = nullptr;
  t.chunkOffsets = nullptr;
  t.stsc = nullptr;
}

void parseM4aContainer(File& f, uint32_t startOff, uint32_t endOff, int depth,
                       M4aTrackInfo& cur, M4aTrackInfo& best) {
  if (depth > 8 || startOff + 8 > endOff) return;
  uint32_t pos = startOff;
  while (pos + 8 <= endOff) {
    if (!f.seek(pos)) break;
    uint8_t hdr[8]{};
    if (f.read(hdr, 8) != 8) break;
    uint32_t boxSize = readBe32(hdr);
    uint32_t hdrLen = 8;
    if (boxSize == 1 && pos + 16 <= endOff) {
      uint8_t ext[8]{};
      if (f.read(ext, 8) != 8) break;
      boxSize = readBe32(ext + 4);
      hdrLen = 16;
    } else if (boxSize == 0) {
      boxSize = endOff - pos;
    }
    if (boxSize < hdrLen || pos + boxSize > endOff) break;

    const uint32_t payloadOff = pos + hdrLen;
    const uint32_t payloadEnd = pos + boxSize;
    const uint32_t payloadLen = payloadEnd - payloadOff;

    if (memcmp(hdr + 4, "moov", 4) == 0 || memcmp(hdr + 4, "mdia", 4) == 0 ||
        memcmp(hdr + 4, "minf", 4) == 0 || memcmp(hdr + 4, "stbl", 4) == 0) {
      parseM4aContainer(f, payloadOff, payloadEnd, depth + 1, cur, best);
    } else if (memcmp(hdr + 4, "trak", 4) == 0) {
      M4aTrackInfo tr{};
      parseM4aContainer(f, payloadOff, payloadEnd, depth + 1, tr, best);
      if (tr.foundAudio && tr.sampleCount > 0 && tr.chunkCount > 0 && !best.foundAudio) {
        best = tr;
      } else {
        freeM4aTrackInfo(tr);
      }
    } else if (memcmp(hdr + 4, "stsd", 4) == 0 && payloadLen >= 16) {
      // Skip 8 bytes (version/flags + entry_count) then inspect first sample entry
      if (f.seek(payloadOff + 8)) {
        uint8_t entryHdr[36]{};
        const size_t n = f.read(entryHdr, sizeof(entryHdr));
        if (n >= 36 && memcmp(entryHdr + 4, "mp4a", 4) == 0) {
          cur.foundAudio = true;
          const uint16_t ch = readBe16(entryHdr + 24);
          const uint32_t sr = readBe32(entryHdr + 32) >> 16;
          if (ch == 1 || ch == 2) cur.channels = ch;
          if (sr >= 8000 && sr <= 96000) cur.sampleRate = sr;
        }
      }
    } else if (memcmp(hdr + 4, "stsz", 4) == 0 && payloadLen >= 12) {
      if (f.seek(payloadOff + 4)) {
        uint8_t b[8]{};
        if (f.read(b, 8) == 8) {
          cur.constantSampleSize = readBe32(b);
          cur.sampleCount = readBe32(b + 4);
          if (cur.constantSampleSize == 0 && cur.sampleCount > 0 && cur.sampleCount <= 200000) {
            cur.sampleSizes = static_cast<uint32_t*>(allocCodecBuf(cur.sampleCount * sizeof(uint32_t)));
            if (cur.sampleSizes != nullptr) {
              uint8_t tmp[512];
              uint32_t idx = 0;
              while (idx < cur.sampleCount) {
                const uint32_t batch = ((cur.sampleCount - idx) > 128) ? 128 : (cur.sampleCount - idx);
                if (f.read(tmp, batch * 4) != batch * 4) break;
                for (uint32_t i = 0; i < batch; ++i) {
                  cur.sampleSizes[idx + i] = readBe32(tmp + i * 4);
                }
                idx += batch;
              }
              cur.sampleCount = idx;
            }
          }
        }
      }
    } else if (memcmp(hdr + 4, "stco", 4) == 0 && payloadLen >= 8) {
      if (f.seek(payloadOff + 4)) {
        uint8_t b[4]{};
        if (f.read(b, 4) == 4) {
          cur.chunkCount = readBe32(b);
          if (cur.chunkCount > 0 && cur.chunkCount <= 200000) {
            cur.chunkOffsets = static_cast<uint32_t*>(allocCodecBuf(cur.chunkCount * sizeof(uint32_t)));
            if (cur.chunkOffsets != nullptr) {
              uint8_t tmp[512];
              uint32_t idx = 0;
              while (idx < cur.chunkCount) {
                const uint32_t batch = ((cur.chunkCount - idx) > 128) ? 128 : (cur.chunkCount - idx);
                if (f.read(tmp, batch * 4) != batch * 4) break;
                for (uint32_t i = 0; i < batch; ++i) {
                  cur.chunkOffsets[idx + i] = readBe32(tmp + i * 4);
                }
                idx += batch;
              }
              cur.chunkCount = idx;
            }
          }
        }
      }
    } else if (memcmp(hdr + 4, "co64", 4) == 0 && payloadLen >= 8) {
      if (f.seek(payloadOff + 4)) {
        uint8_t b[4]{};
        if (f.read(b, 4) == 4) {
          cur.chunkCount = readBe32(b);
          if (cur.chunkCount > 0 && cur.chunkCount <= 200000) {
            cur.chunkOffsets = static_cast<uint32_t*>(allocCodecBuf(cur.chunkCount * sizeof(uint32_t)));
            if (cur.chunkOffsets != nullptr) {
              uint8_t tmp[512];
              uint32_t idx = 0;
              while (idx < cur.chunkCount) {
                const uint32_t batch = ((cur.chunkCount - idx) > 64) ? 64 : (cur.chunkCount - idx);
                if (f.read(tmp, batch * 8) != batch * 8) break;
                for (uint32_t i = 0; i < batch; ++i) {
                  cur.chunkOffsets[idx + i] = readBe32(tmp + i * 8 + 4);
                }
                idx += batch;
              }
              cur.chunkCount = idx;
            }
          }
        }
      }
    } else if (memcmp(hdr + 4, "stsc", 4) == 0 && payloadLen >= 8) {
      if (f.seek(payloadOff + 4)) {
        uint8_t b[4]{};
        if (f.read(b, 4) == 4) {
          cur.stscCount = readBe32(b);
          if (cur.stscCount > 0 && cur.stscCount <= 100000) {
            cur.stsc = static_cast<M4aStscEntry*>(allocCodecBuf(cur.stscCount * sizeof(M4aStscEntry)));
            if (cur.stsc != nullptr) {
              uint8_t tmp[384];
              uint32_t idx = 0;
              while (idx < cur.stscCount) {
                const uint32_t batch = ((cur.stscCount - idx) > 32) ? 32 : (cur.stscCount - idx);
                if (f.read(tmp, batch * 12) != batch * 12) break;
                for (uint32_t i = 0; i < batch; ++i) {
                  cur.stsc[idx + i].firstChunk = readBe32(tmp + i * 12);
                  cur.stsc[idx + i].samplesPerChunk = readBe32(tmp + i * 12 + 4);
                }
                idx += batch;
              }
              cur.stscCount = idx;
            }
          }
        }
      }
    }

    pos = payloadEnd;
  }
}

uint32_t skipId3v2(File& f, uint32_t fileSize) {
  uint8_t hdr[10]{};
  if (f.read(hdr, sizeof(hdr)) == sizeof(hdr) &&
      hdr[0] == 'I' && hdr[1] == 'D' && hdr[2] == '3') {
    const uint32_t tagSize =
        ((static_cast<uint32_t>(hdr[6] & 0x7FU) << 21) |
         (static_cast<uint32_t>(hdr[7] & 0x7FU) << 14) |
         (static_cast<uint32_t>(hdr[8] & 0x7FU) << 7) |
         static_cast<uint32_t>(hdr[9] & 0x7FU)) + 10U;
    if (tagSize < fileSize) {
      return tagSize;
    }
  }
  return 0;
}

}  // namespace

Mp3FileAudioSource::Mp3FileAudioSource(SdMusicLibrary& library)
    : library_(library) {}

Mp3FileAudioSource::~Mp3FileAudioSource() {
  stop();
  if (vorbisAllocBuf_ != nullptr) {
    free(vorbisAllocBuf_);
    vorbisAllocBuf_ = nullptr;
  }
  if (inBuf_ != nullptr) {
    free(inBuf_);
    inBuf_ = nullptr;
  }
  if (decodedPcm_ != nullptr) {
    free(decodedPcm_);
    decodedPcm_ = nullptr;
  }
}

bool Mp3FileAudioSource::ensureBuffers() {
  if (inBuf_ == nullptr) {
    inBuf_ = static_cast<uint8_t*>(allocCodecBuf(kInBufSize));
  }
  if (decodedPcm_ == nullptr) {
    decodedPcm_ = static_cast<int16_t*>(allocCodecBuf(kMaxDecodedSamples * sizeof(int16_t)));
  }
  return (inBuf_ != nullptr && decodedPcm_ != nullptr);
}

void Mp3FileAudioSource::closeAllDecoders() {
  if (flac_ != nullptr) {
    drflac_close(static_cast<drflac*>(flac_));
    flac_ = nullptr;
  }
  if (vorbis_ != nullptr) {
    stb_vorbis_close(static_cast<stb_vorbis*>(vorbis_));
    vorbis_ = nullptr;
  }
  if (m4aSamples_ != nullptr) {
    free(m4aSamples_);
    m4aSamples_ = nullptr;
  }
  m4aSampleCount_ = 0;
  m4aSampleIndex_ = 0;
  if (file_) {
    file_.close();
  }
}

void Mp3FileAudioSource::stop() {
  library_.lock();
  ready_ = false;
  closeAllDecoders();
  if (decoder_ != nullptr) {
    MP3FreeDecoder(decoder_);
    decoder_ = nullptr;
  }
  if (aacDecoder_ != nullptr) {
    AACFreeDecoder(aacDecoder_);
    aacDecoder_ = nullptr;
  }
  library_.unlock();
}

bool Mp3FileAudioSource::resetMp3Decoder() {
  if (decoder_ != nullptr) {
    MP3FreeDecoder(decoder_);
    decoder_ = nullptr;
  }
  decoder_ = MP3InitDecoder();
  return decoder_ != nullptr;
}

bool Mp3FileAudioSource::resetAacDecoder() {
  if (aacDecoder_ != nullptr) {
    AACFreeDecoder(aacDecoder_);
    aacDecoder_ = nullptr;
  }
  aacDecoder_ = AACInitDecoder();
  return aacDecoder_ != nullptr;
}

bool Mp3FileAudioSource::begin(uint16_t startIndex) {
  ready_ = false;
  closeAllDecoders();

  if (library_.trackCount() == 0) {
    return false;
  }

  const uint16_t idx = (startIndex < library_.trackCount()) ? startIndex : 0U;
  if (!openTrack(idx)) {
    return false;
  }

  ready_ = true;
  return true;
}

uint16_t Mp3FileAudioSource::trackCount() const {
  return ready_ ? library_.trackCount() : 0U;
}

const char* Mp3FileAudioSource::trackTitle(uint16_t index) const {
  const SdTrackEntry* entry = library_.trackAt(index);
  if (entry == nullptr || entry->displayTitle == nullptr) {
    return "UNKNOWN";
  }
  return entry->displayTitle;
}

uint32_t Mp3FileAudioSource::durationMs(uint16_t index) const {
  const SdTrackEntry* entry = library_.trackAt(index);
  return (entry != nullptr) ? entry->durationMs : 0U;
}

// --- dr_flac 16KB buffered streaming callbacks (caller already holds library_.lock()) ---

size_t Mp3FileAudioSource::flacOnRead(void* pUserData, void* pBufferOut, size_t bytesToRead) {
  auto* self = static_cast<Mp3FileAudioSource*>(pUserData);
  if (self == nullptr || !self->file_ || pBufferOut == nullptr || bytesToRead == 0) return 0;

  uint8_t* dst = static_cast<uint8_t*>(pBufferOut);
  size_t totalRead = 0;

  while (totalRead < bytesToRead) {
    // Check if current logical position is inside our 16KB RAM cache window
    if (self->flacBufLen_ > 0 &&
        self->flacFilePos_ >= self->flacBufStart_ &&
        self->flacFilePos_ < self->flacBufStart_ + self->flacBufLen_) {
      const uint32_t offsetInBuf = self->flacFilePos_ - self->flacBufStart_;
      const size_t avail = self->flacBufLen_ - offsetInBuf;
      const size_t want = bytesToRead - totalRead;
      const size_t take = (want < avail) ? want : avail;
      memcpy(dst + totalRead, self->inBuf_ + offsetInBuf, take);
      self->flacFilePos_ += static_cast<uint32_t>(take);
      totalRead += take;
      continue;
    }

    // Cache miss: refill 32KB window starting at flacFilePos_ (lock SD only on actual I/O)
    if (self->flacFilePos_ >= self->fileSize_) {
      break;
    }
    self->library_.lock();
    bool seekOk = true;
    if (self->file_.position() != self->flacFilePos_) {
      seekOk = self->file_.seek(self->flacFilePos_);
    }
    const size_t n = seekOk ? self->file_.read(self->inBuf_, kInBufSize) : 0;
    self->library_.unlock();
    if (n == 0) break;
    self->flacBufStart_ = self->flacFilePos_;
    self->flacBufLen_ = static_cast<uint32_t>(n);
  }

  return totalRead;
}

uint32_t Mp3FileAudioSource::flacOnSeek(void* pUserData, int offset, int origin) {
  auto* self = static_cast<Mp3FileAudioSource*>(pUserData);
  if (self == nullptr || !self->file_) return 0;

  int64_t target = 0;
  if (origin == DRFLAC_SEEK_SET) {
    target = offset;
  } else if (origin == DRFLAC_SEEK_CUR) {
    target = static_cast<int64_t>(self->flacFilePos_) + offset;
  } else {
    target = static_cast<int64_t>(self->fileSize_) + offset;
  }
  if (target < 0) target = 0;
  if (target > static_cast<int64_t>(self->fileSize_)) {
    target = static_cast<int64_t>(self->fileSize_);
  }
  // Logical seek only! Actual SD seek is deferred until a cache miss in flacOnRead.
  self->flacFilePos_ = static_cast<uint32_t>(target);
  return 1U;
}

uint32_t Mp3FileAudioSource::flacOnTell(void* pUserData, int64_t* pCursor) {
  auto* self = static_cast<Mp3FileAudioSource*>(pUserData);
  if (self == nullptr || !self->file_ || pCursor == nullptr) return 0;
  *pCursor = static_cast<int64_t>(self->flacFilePos_);
  return 1U;
}

// --- Open per codec (caller holds library_.lock()) ---

bool Mp3FileAudioSource::openMp3Track(uint16_t index) {
  if (!resetMp3Decoder()) {
    return false;
  }

  fileSize_ = static_cast<uint32_t>(file_.size());
  audioStartOffset_ = skipId3v2(file_, fileSize_);
  file_.seek(audioStartOffset_);

  eof_ = false;
  inOffset_ = 0;
  bytesLeft_ = 0;
  decodedFrames_ = 0;
  decodedReadPos_ = 0;
  playedFrames_ = 0;

  refillInput();
  const int sync = MP3FindSyncWord(inBuf_ + inOffset_, bytesLeft_);
  if (sync >= 0) {
    inOffset_ += sync;
    bytesLeft_ -= sync;
    MP3FrameInfo info{};
    if (MP3GetNextFrameInfo(decoder_, &info, inBuf_ + inOffset_) == ERR_MP3_NONE) {
      if (info.samprate > 0) sampleRate_ = static_cast<uint32_t>(info.samprate);
      if (info.bitrate > 0) {
        bitrate_ = static_cast<uint32_t>(info.bitrate);
        SdTrackEntry* entry = library_.mutableTrackAt(index);
        if (entry != nullptr && fileSize_ > audioStartOffset_) {
          entry->durationMs = static_cast<uint32_t>(
              (static_cast<uint64_t>(fileSize_ - audioStartOffset_) * 8000ULL) / bitrate_);
        }
      }
    }
  }
  return true;
}

bool Mp3FileAudioSource::openWavTrack(uint16_t index) {
  uint8_t riff[12]{};
  if (file_.read(riff, sizeof(riff)) != sizeof(riff) ||
      memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) {
    return false;
  }

  bool foundFmt = false;
  bool foundData = false;
  uint16_t audioFormat = 0;
  uint16_t channels = 2;
  uint32_t sr = 44100;
  uint16_t bitsPerSample = 16;
  uint32_t dataSize = 0;

  while (file_.available() >= 8) {
    uint8_t chunkHdr[8]{};
    if (file_.read(chunkHdr, 8) != 8) break;
    const uint32_t chunkSize = readLe32(chunkHdr + 4);
    if (memcmp(chunkHdr, "fmt ", 4) == 0 && chunkSize >= 16) {
      uint8_t fmt[16]{};
      if (file_.read(fmt, 16) != 16) return false;
      audioFormat = readLe16(fmt + 0);
      channels = readLe16(fmt + 2);
      sr = readLe32(fmt + 4);
      bitsPerSample = readLe16(fmt + 14);
      if (chunkSize > 16) {
        file_.seek(file_.position() + (chunkSize - 16));
      }
      foundFmt = true;
    } else if (memcmp(chunkHdr, "data", 4) == 0) {
      dataSize = chunkSize;
      foundData = true;
      break;
    } else {
      const uint32_t skip = chunkSize + (chunkSize & 1U);
      file_.seek(file_.position() + skip);
    }
  }

  if (!foundFmt || !foundData || audioFormat != 1 ||
      (bitsPerSample != 16 && bitsPerSample != 24) ||
      (channels != 1 && channels != 2) || sr == 0) {
    return false;
  }

  wavChannels_ = channels;
  wavBitsPerSample_ = bitsPerSample;
  audioStartOffset_ = static_cast<uint32_t>(file_.position());
  wavDataTotal_ = dataSize;
  wavDataRemaining_ = dataSize;
  sampleRate_ = sr;
  bitrate_ = sr * channels * bitsPerSample;
  playedFrames_ = 0;
  eof_ = (dataSize == 0);

  SdTrackEntry* entry = library_.mutableTrackAt(index);
  if (entry != nullptr) {
    const uint32_t bytesPerSec = sr * channels * (bitsPerSample / 8U);
    entry->durationMs =
        (bytesPerSec > 0) ? static_cast<uint32_t>((static_cast<uint64_t>(dataSize) * 1000ULL) / bytesPerSec)
                          : 0U;
  }
  return true;
}

bool Mp3FileAudioSource::openFlacTrack(uint16_t index) {
  fileSize_ = static_cast<uint32_t>(file_.size());
  flacFilePos_ = 0;
  flacBufStart_ = 0;
  flacBufLen_ = 0;

  auto seekCb = [](void* ud, int off, drflac_seek_origin orig) -> drflac_bool32 {
    return static_cast<drflac_bool32>(flacOnSeek(ud, off, static_cast<int>(orig)));
  };
  auto tellCb = [](void* ud, drflac_int64* cur) -> drflac_bool32 {
    int64_t pos = 0;
    const uint32_t ok = flacOnTell(ud, &pos);
    if (ok && cur != nullptr) *cur = static_cast<drflac_int64>(pos);
    return static_cast<drflac_bool32>(ok);
  };
  drflac* flac = drflac_open(flacOnRead, seekCb, tellCb, this, nullptr);
  if (flac == nullptr) {
    return false;
  }
  flac_ = flac;

  flacChannels_ = static_cast<uint16_t>(flac->channels);
  sampleRate_ = (flac->sampleRate > 0) ? flac->sampleRate : 44100U;
  bitrate_ = sampleRate_ * flacChannels_ * flac->bitsPerSample;
  playedFrames_ = 0;
  eof_ = false;

  SdTrackEntry* entry = library_.mutableTrackAt(index);
  if (entry != nullptr && flac->totalPCMFrameCount > 0 && sampleRate_ > 0) {
    entry->durationMs =
        static_cast<uint32_t>((flac->totalPCMFrameCount * 1000ULL) / sampleRate_);
  }
  return true;
}

bool Mp3FileAudioSource::openOggTrack(uint16_t index) {
  const SdTrackEntry* entry = library_.trackAt(index);
  if (entry == nullptr || entry->fullPath == nullptr) return false;

  String vfsPath = String("/sd") + entry->fullPath;
  int err = 0;
  // Use a PSRAM arena for stb_vorbis so OGG decoding consumes 0 bytes of precious internal DRAM!
  constexpr int kVorbisArenaBytes = 320 * 1024;
  if (vorbisAllocBuf_ == nullptr && psramFound()) {
    vorbisAllocBuf_ = static_cast<uint8_t*>(ps_malloc(kVorbisArenaBytes));
  }
  stb_vorbis_alloc alloc{};
  stb_vorbis_alloc* allocPtr = nullptr;
  if (vorbisAllocBuf_ != nullptr) {
    alloc.alloc_buffer = reinterpret_cast<char*>(vorbisAllocBuf_);
    alloc.alloc_buffer_length_in_bytes = kVorbisArenaBytes;
    allocPtr = &alloc;
  }
  stb_vorbis* v = stb_vorbis_open_filename(vfsPath.c_str(), &err, allocPtr);
  if (v == nullptr) {
    return false;
  }
  vorbis_ = v;

  const stb_vorbis_info info = stb_vorbis_get_info(v);
  sampleRate_ = (info.sample_rate > 0) ? info.sample_rate : 44100U;
  bitrate_ = 192000;
  playedFrames_ = 0;
  eof_ = false;

  SdTrackEntry* mutEntry = library_.mutableTrackAt(index);
  if (mutEntry != nullptr) {
    const float secs = stb_vorbis_stream_length_in_seconds(v);
    if (secs > 0.0f) {
      mutEntry->durationMs = static_cast<uint32_t>(secs * 1000.0f);
    }
  }
  return true;
}

bool Mp3FileAudioSource::openAiffTrack(uint16_t index) {
  fileSize_ = static_cast<uint32_t>(file_.size());
  uint8_t form[12]{};
  if (file_.read(form, 12) != 12 || memcmp(form, "FORM", 4) != 0 ||
      (memcmp(form + 8, "AIFF", 4) != 0 && memcmp(form + 8, "AIFC", 4) != 0)) {
    return false;
  }

  bool gotComm = false;
  bool gotSsnd = false;
  uint32_t totalSampleFrames = 0;

  while (file_.available()) {
    uint8_t chdr[8]{};
    if (file_.read(chdr, 8) != 8) break;
    const uint32_t csize = readBe32(chdr + 4);
    const uint32_t cpos = static_cast<uint32_t>(file_.position());
    const uint32_t nextPos = cpos + csize + (csize & 1U);

    if (memcmp(chdr, "COMM", 4) == 0 && csize >= 18) {
      uint8_t comm[18]{};
      if (file_.read(comm, 18) == 18) {
        wavChannels_ = readBe16(comm);
        totalSampleFrames = readBe32(comm + 2);
        wavBitsPerSample_ = readBe16(comm + 6);
        sampleRate_ = readIeee80SampleRate(comm + 8);
        if ((wavChannels_ == 1 || wavChannels_ == 2) &&
            (wavBitsPerSample_ == 16 || wavBitsPerSample_ == 24) &&
            sampleRate_ >= 8000 && sampleRate_ <= 96000) {
          gotComm = true;
        }
      }
    } else if (memcmp(chdr, "SSND", 4) == 0 && csize >= 8) {
      uint8_t ssnd[8]{};
      if (file_.read(ssnd, 8) == 8) {
        const uint32_t ssndOffset = readBe32(ssnd);
        audioStartOffset_ = cpos + 8U + ssndOffset;
        wavDataTotal_ = (csize > 8U + ssndOffset) ? (csize - 8U - ssndOffset) : 0U;
        wavDataRemaining_ = wavDataTotal_;
        gotSsnd = true;
      }
    }

    if (gotComm && gotSsnd) break;
    if (!file_.seek(nextPos)) break;
  }

  if (!gotComm || !gotSsnd || wavDataTotal_ == 0) return false;
  if (!file_.seek(audioStartOffset_)) return false;

  bitrate_ = sampleRate_ * wavChannels_ * wavBitsPerSample_;
  playedFrames_ = 0;
  eof_ = false;

  SdTrackEntry* mutEntry = library_.mutableTrackAt(index);
  if (mutEntry != nullptr && sampleRate_ > 0) {
    const uint32_t bytesPerFrame = static_cast<uint32_t>(wavChannels_) * (wavBitsPerSample_ / 8U);
    const uint64_t frames = (totalSampleFrames > 0) ? totalSampleFrames : (wavDataTotal_ / bytesPerFrame);
    mutEntry->durationMs = static_cast<uint32_t>((frames * 1000ULL) / sampleRate_);
  }
  return true;
}

bool Mp3FileAudioSource::openAacTrack(uint16_t index) {
  if (!resetAacDecoder()) return false;
  fileSize_ = static_cast<uint32_t>(file_.size());
  audioStartOffset_ = skipId3v2(file_, fileSize_);
  if (!file_.seek(audioStartOffset_)) return false;

  inOffset_ = 0;
  bytesLeft_ = 0;
  decodedFrames_ = 0;
  decodedReadPos_ = 0;
  playedFrames_ = 0;
  eof_ = false;
  sampleRate_ = 44100U;
  bitrate_ = 128000;
  aacChannels_ = 2;

  if (!decodeNextAacFrame()) {
    return false;
  }

  AACFrameInfo info{};
  AACGetLastFrameInfo(aacDecoder_, &info);
  if (info.sampRateOut > 0) sampleRate_ = static_cast<uint32_t>(info.sampRateOut);
  if (info.bitRate > 0) bitrate_ = static_cast<uint32_t>(info.bitRate);

  SdTrackEntry* mutEntry = library_.mutableTrackAt(index);
  if (mutEntry != nullptr && bitrate_ > 0 && fileSize_ > audioStartOffset_) {
    const uint64_t audioBytes = fileSize_ - audioStartOffset_;
    mutEntry->durationMs = static_cast<uint32_t>((audioBytes * 8000ULL) / bitrate_);
  }
  return true;
}

bool Mp3FileAudioSource::openM4aTrack(uint16_t index) {
  if (!resetAacDecoder()) return false;
  fileSize_ = static_cast<uint32_t>(file_.size());

  M4aTrackInfo cur{};
  M4aTrackInfo best{};
  parseM4aContainer(file_, 0, fileSize_, 0, cur, best);
  freeM4aTrackInfo(cur);

  if (!best.foundAudio || best.sampleCount == 0 || best.chunkCount == 0 ||
      best.chunkOffsets == nullptr || (best.constantSampleSize == 0 && best.sampleSizes == nullptr)) {
    freeM4aTrackInfo(best);
    return false;
  }

  m4aSamples_ = static_cast<M4aSample*>(allocCodecBuf(best.sampleCount * sizeof(M4aSample)));
  if (m4aSamples_ == nullptr) {
    freeM4aTrackInfo(best);
    return false;
  }

  // Expand stsc + stco + stsz into flat sample table
  uint32_t sampleIdx = 0;
  uint32_t stscIdx = 0;
  for (uint32_t chunkIdx = 0; chunkIdx < best.chunkCount && sampleIdx < best.sampleCount; ++chunkIdx) {
    const uint32_t chunkNum1 = chunkIdx + 1U;
    while (stscIdx + 1U < best.stscCount && best.stsc[stscIdx + 1U].firstChunk <= chunkNum1) {
      ++stscIdx;
    }
    const uint32_t spc = (best.stsc != nullptr && stscIdx < best.stscCount)
                             ? best.stsc[stscIdx].samplesPerChunk
                             : 1U;
    uint32_t off = best.chunkOffsets[chunkIdx];
    for (uint32_t k = 0; k < spc && sampleIdx < best.sampleCount; ++k) {
      const uint32_t sz = (best.constantSampleSize > 0)
                              ? best.constantSampleSize
                              : best.sampleSizes[sampleIdx];
      m4aSamples_[sampleIdx].offset = off;
      m4aSamples_[sampleIdx].size = sz;
      off += sz;
      ++sampleIdx;
    }
  }

  m4aSampleCount_ = sampleIdx;
  m4aSampleIndex_ = 0;
  sampleRate_ = best.sampleRate;
  aacChannels_ = best.channels;
  aacSamplesPerFrame_ = 1024;
  freeM4aTrackInfo(best);

  if (m4aSampleCount_ == 0) return false;

  AACFrameInfo rawInfo{};
  rawInfo.nChans = aacChannels_;
  rawInfo.sampRateCore = static_cast<int>(sampleRate_);
  rawInfo.profile = AAC_PROFILE_LC;
  if (AACSetRawBlockParams(aacDecoder_, 0, &rawInfo) != 0) {
    return false;
  }

  decodedFrames_ = 0;
  decodedReadPos_ = 0;
  playedFrames_ = 0;
  eof_ = false;
  bitrate_ = 256000;

  if (!decodeNextM4aFrame()) {
    return false;
  }

  SdTrackEntry* mutEntry = library_.mutableTrackAt(index);
  if (mutEntry != nullptr && sampleRate_ > 0) {
    const uint64_t totalFrames = static_cast<uint64_t>(m4aSampleCount_) * aacSamplesPerFrame_;
    mutEntry->durationMs = static_cast<uint32_t>((totalFrames * 1000ULL) / sampleRate_);
    if (mutEntry->durationMs > 0) {
      bitrate_ = static_cast<uint32_t>((static_cast<uint64_t>(fileSize_) * 8000ULL) / mutEntry->durationMs);
    }
  }
  return true;
}

bool Mp3FileAudioSource::openTrack(uint16_t index) {
  if (!ensureBuffers()) {
    return false;
  }
  library_.lock();
  const SdTrackEntry* entry = library_.trackAt(index);
  if (entry == nullptr) {
    library_.unlock();
    return false;
  }

  closeAllDecoders();
  currentTrack_ = index;
  activeCodec_ = entry->codec;

  bool ok = false;
  if (activeCodec_ == AudioCodecType::Ogg) {
    ok = openOggTrack(index);
  } else {
    file_ = library_.openFile(index);
    if (file_) {
      if (activeCodec_ == AudioCodecType::Wav) {
        ok = openWavTrack(index);
      } else if (activeCodec_ == AudioCodecType::Aiff) {
        ok = openAiffTrack(index);
      } else if (activeCodec_ == AudioCodecType::Flac) {
        ok = openFlacTrack(index);
      } else if (activeCodec_ == AudioCodecType::Aac) {
        ok = openAacTrack(index);
      } else if (activeCodec_ == AudioCodecType::M4a) {
        ok = openM4aTrack(index);
      } else {
        ok = openMp3Track(index);
      }
    }
  }

  if (!ok) {
    closeAllDecoders();
    library_.unlock();
    return false;
  }

  library_.unlock();
  return true;
}

bool Mp3FileAudioSource::seekToMs(uint32_t targetMs) {
  if (!ready_) return false;
  library_.lock();

  const uint32_t durMs = durationMs(currentTrack_);
  if (durMs > 0 && targetMs > durMs) {
    targetMs = durMs;
  }

  bool ok = false;
  const uint64_t targetFrame = (static_cast<uint64_t>(targetMs) * sampleRate_) / 1000ULL;

  if (activeCodec_ == AudioCodecType::Flac && flac_ != nullptr) {
    auto* flac = static_cast<drflac*>(flac_);
    uint64_t clamped = targetFrame;
    if (flac->totalPCMFrameCount > 0 && clamped >= flac->totalPCMFrameCount) {
      clamped = (flac->totalPCMFrameCount > 1) ? (flac->totalPCMFrameCount - 1) : 0;
    }
    ok = (drflac_seek_to_pcm_frame(flac, clamped) == DRFLAC_TRUE);
    if (ok) {
      playedFrames_ = clamped;
      eof_ = false;
    }
  } else if (activeCodec_ == AudioCodecType::Ogg && vorbis_ != nullptr) {
    auto* v = static_cast<stb_vorbis*>(vorbis_);
    ok = (stb_vorbis_seek(v, static_cast<unsigned int>(targetFrame)) != 0);
    if (ok) {
      playedFrames_ = targetFrame;
      eof_ = false;
    }
  } else if ((activeCodec_ == AudioCodecType::Wav || activeCodec_ == AudioCodecType::Aiff) && file_) {
    const uint32_t bytesPerFrame = static_cast<uint32_t>(wavChannels_) * (wavBitsPerSample_ / 8U);
    if (bytesPerFrame > 0) {
      uint64_t byteOff = targetFrame * bytesPerFrame;
      if (byteOff > wavDataTotal_) byteOff = wavDataTotal_;
      byteOff -= (byteOff % bytesPerFrame);
      if (file_.seek(audioStartOffset_ + static_cast<uint32_t>(byteOff))) {
        wavDataRemaining_ = wavDataTotal_ - static_cast<uint32_t>(byteOff);
        playedFrames_ = byteOff / bytesPerFrame;
        eof_ = (wavDataRemaining_ == 0);
        ok = true;
      }
    }
  } else if (activeCodec_ == AudioCodecType::M4a && m4aSamples_ != nullptr && m4aSampleCount_ > 0) {
    uint32_t targetIdx = static_cast<uint32_t>(targetFrame / aacSamplesPerFrame_);
    if (targetIdx >= m4aSampleCount_) targetIdx = m4aSampleCount_ - 1U;
    m4aSampleIndex_ = targetIdx;
    if (aacDecoder_ != nullptr) {
      AACFlushCodec(aacDecoder_);
    }
    decodedFrames_ = 0;
    decodedReadPos_ = 0;
    eof_ = false;
    playedFrames_ = static_cast<uint64_t>(targetIdx) * aacSamplesPerFrame_;
    ok = true;
  } else if (activeCodec_ == AudioCodecType::Aac && file_) {
    uint32_t targetOffset = audioStartOffset_;
    if (durMs > 0 && fileSize_ > audioStartOffset_) {
      const uint64_t audioBytes = fileSize_ - audioStartOffset_;
      targetOffset = audioStartOffset_ + static_cast<uint32_t>((audioBytes * targetMs) / durMs);
    } else if (bitrate_ > 0) {
      targetOffset = audioStartOffset_ +
                     static_cast<uint32_t>((static_cast<uint64_t>(targetMs) * bitrate_) / 8000ULL);
    }
    if (targetOffset >= fileSize_) {
      targetOffset = (fileSize_ > 1) ? (fileSize_ - 1U) : audioStartOffset_;
    }
    if (file_.seek(targetOffset)) {
      if (aacDecoder_ != nullptr) AACFlushCodec(aacDecoder_);
      inOffset_ = 0;
      bytesLeft_ = 0;
      decodedFrames_ = 0;
      decodedReadPos_ = 0;
      eof_ = false;
      playedFrames_ = targetFrame;
      ok = true;
    }
  } else if (activeCodec_ == AudioCodecType::Mp3 && file_) {
    uint32_t targetOffset = audioStartOffset_;
    if (durMs > 0 && fileSize_ > audioStartOffset_) {
      const uint64_t audioBytes = fileSize_ - audioStartOffset_;
      targetOffset = audioStartOffset_ +
                     static_cast<uint32_t>((audioBytes * targetMs) / durMs);
    } else if (bitrate_ > 0) {
      targetOffset = audioStartOffset_ +
                     static_cast<uint32_t>((static_cast<uint64_t>(targetMs) * bitrate_) / 8000ULL);
    }
    if (targetOffset >= fileSize_) {
      targetOffset = (fileSize_ > 1) ? (fileSize_ - 1U) : audioStartOffset_;
    }
    if (file_.seek(targetOffset)) {
      resetMp3Decoder();
      inOffset_ = 0;
      bytesLeft_ = 0;
      decodedFrames_ = 0;
      decodedReadPos_ = 0;
      eof_ = false;
      playedFrames_ = targetFrame;
      ok = true;
    }
  }

  library_.unlock();
  return ok;
}

uint32_t Mp3FileAudioSource::positionMs() const {
  if (sampleRate_ == 0) return 0;
  return static_cast<uint32_t>((playedFrames_ * 1000ULL) / sampleRate_);
}

bool Mp3FileAudioSource::refillInput() {
  if (eof_ || !file_) return false;

  if (inOffset_ > 0) {
    if (bytesLeft_ > 0) {
      memmove(inBuf_, inBuf_ + inOffset_, static_cast<size_t>(bytesLeft_));
    }
    inOffset_ = 0;
  }

  const size_t space = kInBufSize - static_cast<size_t>(bytesLeft_);
  if (space == 0) return true;

  library_.lock();
  const size_t n = file_.read(inBuf_ + bytesLeft_, space);
  library_.unlock();
  if (n == 0) {
    eof_ = true;
    return false;
  }
  bytesLeft_ += static_cast<int>(n);
  return true;
}

bool Mp3FileAudioSource::decodeNextMp3Frame() {
  if (!file_ || decoder_ == nullptr) return false;

  for (int attempts = 0; attempts < 64; ++attempts) {
    if (bytesLeft_ < MAINBUF_SIZE && !eof_) {
      refillInput();
    }
    if (bytesLeft_ <= 0) return false;

    const int sync = MP3FindSyncWord(inBuf_ + inOffset_, bytesLeft_);
    if (sync < 0) {
      if (eof_) {
        bytesLeft_ = 0;
        return false;
      }
      inBuf_[0] = inBuf_[inOffset_ + bytesLeft_ - 1];
      inOffset_ = 0;
      bytesLeft_ = 1;
      refillInput();
      continue;
    }

    inOffset_ += sync;
    bytesLeft_ -= sync;
    if (bytesLeft_ < MAINBUF_SIZE && !eof_) {
      refillInput();
    }

    unsigned char* readPtr = inBuf_ + inOffset_;
    int left = bytesLeft_;
    const int err = MP3Decode(decoder_, &readPtr, &left, decodedPcm_, 0);
    inOffset_ = static_cast<int>(readPtr - inBuf_);
    bytesLeft_ = left;

    if (err == ERR_MP3_NONE) {
      MP3FrameInfo info{};
      MP3GetLastFrameInfo(decoder_, &info);
      if (info.outputSamps <= 0) continue;
      if (info.samprate > 0) sampleRate_ = static_cast<uint32_t>(info.samprate);
      if (info.nChans == 1) {
        const size_t monoFrames = static_cast<size_t>(info.outputSamps);
        for (size_t i = monoFrames; i > 0; --i) {
          const int16_t s = decodedPcm_[i - 1];
          decodedPcm_[(i - 1) * 2] = s;
          decodedPcm_[(i - 1) * 2 + 1] = s;
        }
        decodedFrames_ = monoFrames;
      } else {
        decodedFrames_ = static_cast<size_t>(info.outputSamps) / 2U;
      }
      decodedReadPos_ = 0;
      return true;
    }

    if (err == ERR_MP3_INDATA_UNDERFLOW || err == ERR_MP3_MAINDATA_UNDERFLOW) {
      if (eof_ || !refillInput()) return false;
      continue;
    }

    if (bytesLeft_ > 0) {
      ++inOffset_;
      --bytesLeft_;
    }
  }

  return false;
}

size_t Mp3FileAudioSource::readWavFrames(int16_t* stereoOut, size_t maxFrames) {
  if (!file_ || wavDataRemaining_ == 0 || maxFrames == 0) {
    eof_ = true;
    return 0;
  }

  const size_t bytesPerSample = wavBitsPerSample_ / 8U;
  const size_t bytesPerFrame = static_cast<size_t>(wavChannels_) * bytesPerSample;
  const size_t availFrames = wavDataRemaining_ / bytesPerFrame;
  size_t framesToRead = (maxFrames < availFrames) ? maxFrames : availFrames;
  if (framesToRead == 0) {
    wavDataRemaining_ = 0;
    eof_ = true;
    return 0;
  }

  if (wavBitsPerSample_ == 16) {
    if (wavChannels_ == 2) {
      library_.lock();
      const size_t nBytes = file_.read(reinterpret_cast<uint8_t*>(stereoOut), framesToRead * 4U);
      library_.unlock();
      const size_t gotFrames = nBytes / 4U;
      wavDataRemaining_ = (wavDataRemaining_ > gotFrames * 4U) ? (wavDataRemaining_ - gotFrames * 4U) : 0U;
      playedFrames_ += gotFrames;
      if (gotFrames == 0) eof_ = true;
      return gotFrames;
    }

    library_.lock();
    const size_t nBytes = file_.read(reinterpret_cast<uint8_t*>(stereoOut), framesToRead * 2U);
    library_.unlock();
    const size_t gotFrames = nBytes / 2U;
    for (size_t i = gotFrames; i > 0; --i) {
      const int16_t s = stereoOut[i - 1];
      stereoOut[(i - 1) * 2] = s;
      stereoOut[(i - 1) * 2 + 1] = s;
    }
    wavDataRemaining_ = (wavDataRemaining_ > gotFrames * 2U) ? (wavDataRemaining_ - gotFrames * 2U) : 0U;
    playedFrames_ += gotFrames;
    if (gotFrames == 0) eof_ = true;
    return gotFrames;
  }

  // 24-bit signed little-endian PCM WAV -> 16-bit stereo
  const size_t maxRawFrames = kInBufSize / bytesPerFrame;
  if (framesToRead > maxRawFrames) framesToRead = maxRawFrames;
  library_.lock();
  const size_t nBytes = file_.read(inBuf_, framesToRead * bytesPerFrame);
  library_.unlock();
  const size_t gotFrames = nBytes / bytesPerFrame;
  for (size_t i = 0; i < gotFrames; ++i) {
    const uint8_t* p = inBuf_ + i * bytesPerFrame;
    const int16_t sL = static_cast<int16_t>((static_cast<uint16_t>(p[2]) << 8) | p[1]);
    const int16_t sR = (wavChannels_ == 2)
                           ? static_cast<int16_t>((static_cast<uint16_t>(p[5]) << 8) | p[4])
                           : sL;
    stereoOut[i * 2] = sL;
    stereoOut[i * 2 + 1] = sR;
  }
  wavDataRemaining_ =
      (wavDataRemaining_ > gotFrames * bytesPerFrame) ? (wavDataRemaining_ - gotFrames * bytesPerFrame) : 0U;
  playedFrames_ += gotFrames;
  if (gotFrames == 0) eof_ = true;
  return gotFrames;
}

size_t Mp3FileAudioSource::readFlacFrames(int16_t* stereoOut, size_t maxFrames) {
  if (flac_ == nullptr || maxFrames == 0) return 0;
  auto* flac = static_cast<drflac*>(flac_);

  // Do NOT hold library_.lock() across the whole decode: flacOnRead() locks only on
  // actual SD cache misses, so 32KB RAM cache hits keep decoding smoothly even while
  // Core 0 is browsing directories on the SD card.
  if (flacChannels_ == 2) {
    const drflac_uint64 got = drflac_read_pcm_frames_s16(flac, maxFrames, stereoOut);
    playedFrames_ += got;
    return static_cast<size_t>(got);
  }

  // Mono FLAC -> duplicate to stereo
  const drflac_uint64 got = drflac_read_pcm_frames_s16(flac, maxFrames, stereoOut);
  for (size_t i = static_cast<size_t>(got); i > 0; --i) {
    const int16_t s = stereoOut[i - 1];
    stereoOut[(i - 1) * 2] = s;
    stereoOut[(i - 1) * 2 + 1] = s;
  }
  playedFrames_ += got;
  return static_cast<size_t>(got);
}

size_t Mp3FileAudioSource::readOggFrames(int16_t* stereoOut, size_t maxFrames) {
  if (vorbis_ == nullptr || maxFrames == 0) return 0;
  auto* v = static_cast<stb_vorbis*>(vorbis_);

  library_.lock();
  const int got = stb_vorbis_get_samples_short_interleaved(
      v, 2, stereoOut, static_cast<int>(maxFrames * 2U));
  library_.unlock();
  if (got <= 0) return 0;
  playedFrames_ += static_cast<uint64_t>(got);
  return static_cast<size_t>(got);
}

bool Mp3FileAudioSource::decodeNextAacFrame() {
  if (!file_ || aacDecoder_ == nullptr) return false;

  for (int attempts = 0; attempts < 64; ++attempts) {
    if (bytesLeft_ < AAC_MAINBUF_SIZE && !eof_) {
      refillInput();
    }
    if (bytesLeft_ <= 0) return false;

    const int sync = AACFindSyncWord(inBuf_ + inOffset_, bytesLeft_);
    if (sync < 0) {
      if (eof_) {
        bytesLeft_ = 0;
        return false;
      }
      inBuf_[0] = inBuf_[inOffset_ + bytesLeft_ - 1];
      inOffset_ = 0;
      bytesLeft_ = 1;
      refillInput();
      continue;
    }

    inOffset_ += sync;
    bytesLeft_ -= sync;
    if (bytesLeft_ < AAC_MAINBUF_SIZE && !eof_) {
      refillInput();
    }

    unsigned char* readPtr = inBuf_ + inOffset_;
    int left = bytesLeft_;
    const int err = AACDecode(aacDecoder_, &readPtr, &left, decodedPcm_);
    inOffset_ = static_cast<int>(readPtr - inBuf_);
    bytesLeft_ = left;

    if (err == ERR_AAC_NONE) {
      AACFrameInfo info{};
      AACGetLastFrameInfo(aacDecoder_, &info);
      if (info.outputSamps <= 0) continue;
      if (info.sampRateOut > 0) sampleRate_ = static_cast<uint32_t>(info.sampRateOut);
      if (info.nChans == 1) {
        const size_t monoFrames = static_cast<size_t>(info.outputSamps);
        for (size_t i = monoFrames; i > 0; --i) {
          const int16_t s = decodedPcm_[i - 1];
          decodedPcm_[(i - 1) * 2] = s;
          decodedPcm_[(i - 1) * 2 + 1] = s;
        }
        decodedFrames_ = monoFrames;
      } else {
        decodedFrames_ = static_cast<size_t>(info.outputSamps) / 2U;
      }
      decodedReadPos_ = 0;
      return true;
    }

    if (err == ERR_AAC_INDATA_UNDERFLOW) {
      if (eof_ || !refillInput()) return false;
      continue;
    }

    if (bytesLeft_ > 0) {
      ++inOffset_;
      --bytesLeft_;
    }
  }
  return false;
}

bool Mp3FileAudioSource::decodeNextM4aFrame() {
  if (!file_ || aacDecoder_ == nullptr || m4aSamples_ == nullptr) return false;

  while (m4aSampleIndex_ < m4aSampleCount_) {
    const M4aSample& s = m4aSamples_[m4aSampleIndex_++];
    if (s.size == 0 || s.size > kInBufSize) continue;

    library_.lock();
    const bool okSeek = file_.seek(s.offset);
    const size_t nRead = okSeek ? file_.read(inBuf_, s.size) : 0;
    library_.unlock();
    if (nRead != s.size) {
      eof_ = true;
      return false;
    }

    unsigned char* readPtr = inBuf_;
    int left = static_cast<int>(nRead);
    const int err = AACDecode(aacDecoder_, &readPtr, &left, decodedPcm_);
    if (err != ERR_AAC_NONE) continue;

    AACFrameInfo info{};
    AACGetLastFrameInfo(aacDecoder_, &info);
    if (info.outputSamps <= 0) continue;
    if (info.sampRateOut > 0) sampleRate_ = static_cast<uint32_t>(info.sampRateOut);
    if (info.nChans == 1) {
      const size_t monoFrames = static_cast<size_t>(info.outputSamps);
      for (size_t i = monoFrames; i > 0; --i) {
        const int16_t v = decodedPcm_[i - 1];
        decodedPcm_[(i - 1) * 2] = v;
        decodedPcm_[(i - 1) * 2 + 1] = v;
      }
      decodedFrames_ = monoFrames;
    } else {
      decodedFrames_ = static_cast<size_t>(info.outputSamps) / 2U;
    }
    if (decodedFrames_ > 0) {
      aacSamplesPerFrame_ = static_cast<uint32_t>(decodedFrames_);
    }
    decodedReadPos_ = 0;
    return true;
  }

  eof_ = true;
  return false;
}

size_t Mp3FileAudioSource::readAiffFrames(int16_t* stereoOut, size_t maxFrames) {
  if (!file_ || wavDataRemaining_ == 0 || maxFrames == 0) {
    eof_ = true;
    return 0;
  }
  const size_t bytesPerSample = wavBitsPerSample_ / 8U;
  const size_t bytesPerFrame = static_cast<size_t>(wavChannels_) * bytesPerSample;
  const size_t availFrames = wavDataRemaining_ / bytesPerFrame;
  size_t framesToRead = (maxFrames < availFrames) ? maxFrames : availFrames;
  const size_t maxRawFrames = kInBufSize / bytesPerFrame;
  if (framesToRead > maxRawFrames) framesToRead = maxRawFrames;
  if (framesToRead == 0) {
    wavDataRemaining_ = 0;
    eof_ = true;
    return 0;
  }

  library_.lock();
  const size_t nBytes = file_.read(inBuf_, framesToRead * bytesPerFrame);
  library_.unlock();
  const size_t gotFrames = nBytes / bytesPerFrame;

  for (size_t i = 0; i < gotFrames; ++i) {
    const uint8_t* p = inBuf_ + i * bytesPerFrame;
    int16_t sL = 0;
    int16_t sR = 0;
    if (wavBitsPerSample_ == 16) {
      sL = static_cast<int16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
      sR = (wavChannels_ == 2)
               ? static_cast<int16_t>((static_cast<uint16_t>(p[2]) << 8) | p[3])
               : sL;
    } else {
      // 24-bit big-endian signed PCM -> top 16 bits
      sL = static_cast<int16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
      sR = (wavChannels_ == 2)
               ? static_cast<int16_t>((static_cast<uint16_t>(p[3]) << 8) | p[4])
               : sL;
    }
    stereoOut[i * 2] = sL;
    stereoOut[i * 2 + 1] = sR;
  }

  wavDataRemaining_ =
      (wavDataRemaining_ > gotFrames * bytesPerFrame) ? (wavDataRemaining_ - gotFrames * bytesPerFrame) : 0U;
  playedFrames_ += gotFrames;
  if (gotFrames == 0) eof_ = true;
  return gotFrames;
}

size_t Mp3FileAudioSource::readFrames(int16_t* stereoOut, size_t maxFrames) {
  if (!ready_ || stereoOut == nullptr || maxFrames == 0) {
    return 0;
  }

  if (activeCodec_ == AudioCodecType::Wav) {
    return readWavFrames(stereoOut, maxFrames);
  }
  if (activeCodec_ == AudioCodecType::Aiff) {
    return readAiffFrames(stereoOut, maxFrames);
  }
  if (activeCodec_ == AudioCodecType::Flac) {
    return readFlacFrames(stereoOut, maxFrames);
  }
  if (activeCodec_ == AudioCodecType::Ogg) {
    return readOggFrames(stereoOut, maxFrames);
  }

  size_t written = 0;
  while (written < maxFrames) {
    if (decodedReadPos_ >= decodedFrames_) {
      bool got = false;
      if (activeCodec_ == AudioCodecType::Aac) {
        got = decodeNextAacFrame();
      } else if (activeCodec_ == AudioCodecType::M4a) {
        got = decodeNextM4aFrame();
      } else {
        got = decodeNextMp3Frame();
      }
      if (!got) break;
    }
    const size_t avail = decodedFrames_ - decodedReadPos_;
    const size_t copyFrames = (maxFrames - written < avail) ? (maxFrames - written) : avail;
    memcpy(stereoOut + written * 2, decodedPcm_ + decodedReadPos_ * 2,
           copyFrames * 2 * sizeof(int16_t));
    decodedReadPos_ += copyFrames;
    written += copyFrames;
    playedFrames_ += copyFrames;
  }
  return written;
}
