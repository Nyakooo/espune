#include "audio_mp3.h"

#include <string.h>

namespace {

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

Mp3FileAudioSource::Mp3FileAudioSource(const Mp3TrackSpec* tracks, uint8_t trackCount)
    : tracks_(tracks), requestedCount_(trackCount) {}

Mp3FileAudioSource::~Mp3FileAudioSource() {
  closeFile();
  if (decoder_ != nullptr) {
    MP3FreeDecoder(decoder_);
    decoder_ = nullptr;
  }
}

void Mp3FileAudioSource::closeFile() {
  if (file_) {
    file_.close();
  }
}

bool Mp3FileAudioSource::resetDecoder() {
  if (decoder_ != nullptr) {
    MP3FreeDecoder(decoder_);
    decoder_ = nullptr;
  }
  decoder_ = MP3InitDecoder();
  return decoder_ != nullptr;
}

bool Mp3FileAudioSource::probeTrackDuration(uint8_t index) {
  File f = LittleFS.open(activeTracks_[index].filePath, "r");
  if (!f) {
    return false;
  }
  const uint32_t sz = static_cast<uint32_t>(f.size());
  const uint32_t offset = skipId3v2(f, sz);
  f.seek(offset);

  const size_t n = f.read(inBuf_, sizeof(inBuf_));
  f.close();

  uint32_t br = 128000;
  if (n > 0 && decoder_ != nullptr) {
    const int sync = MP3FindSyncWord(inBuf_, static_cast<int>(n));
    if (sync >= 0) {
      MP3FrameInfo info{};
      if (MP3GetNextFrameInfo(decoder_, &info, inBuf_ + sync) == ERR_MP3_NONE &&
          info.bitrate > 0) {
        br = static_cast<uint32_t>(info.bitrate);
      }
    }
  }
  trackDurationsMs_[index] =
      (sz > offset && br > 0)
          ? static_cast<uint32_t>((static_cast<uint64_t>(sz - offset) * 8000ULL) / br)
          : 0U;
  return true;
}

bool Mp3FileAudioSource::begin() {
  ready_ = false;
  activeCount_ = 0;

  if (!LittleFS.begin(false)) {
    return false;
  }
  if (!resetDecoder()) {
    return false;
  }

  for (uint8_t i = 0; i < requestedCount_ && activeCount_ < kMaxTracks; ++i) {
    if (tracks_[i].filePath != nullptr && LittleFS.exists(tracks_[i].filePath)) {
      activeTracks_[activeCount_] = tracks_[i];
      probeTrackDuration(activeCount_);
      ++activeCount_;
    }
  }

  if (activeCount_ == 0) {
    return false;
  }

  if (!openTrack(0)) {
    return false;
  }
  ready_ = true;
  return true;
}

uint8_t Mp3FileAudioSource::trackCount() const {
  return ready_ ? activeCount_ : 0;
}

const char* Mp3FileAudioSource::trackTitle(uint8_t index) const {
  if (index >= activeCount_) {
    return "UNKNOWN";
  }
  return activeTracks_[index].displayTitle;
}

uint32_t Mp3FileAudioSource::durationMs(uint8_t index) const {
  if (index >= activeCount_) {
    return 0;
  }
  return trackDurationsMs_[index];
}

bool Mp3FileAudioSource::openTrack(uint8_t index) {
  if (index >= activeCount_) {
    return false;
  }
  closeFile();
  if (!resetDecoder()) {
    return false;
  }

  file_ = LittleFS.open(activeTracks_[index].filePath, "r");
  if (!file_) {
    return false;
  }

  currentTrack_ = index;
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
      if (info.samprate > 0) {
        sampleRate_ = static_cast<uint32_t>(info.samprate);
      }
      if (info.bitrate > 0) {
        bitrate_ = static_cast<uint32_t>(info.bitrate);
        if (fileSize_ > audioStartOffset_) {
          trackDurationsMs_[index] = static_cast<uint32_t>(
              (static_cast<uint64_t>(fileSize_ - audioStartOffset_) * 8000ULL) / bitrate_);
        }
      }
    }
  }

  return true;
}

uint32_t Mp3FileAudioSource::positionMs() const {
  if (sampleRate_ == 0) {
    return 0;
  }
  return static_cast<uint32_t>((playedFrames_ * 1000ULL) / sampleRate_);
}

bool Mp3FileAudioSource::refillInput() {
  if (eof_ || !file_) {
    return false;
  }

  if (inOffset_ > 0) {
    if (bytesLeft_ > 0) {
      memmove(inBuf_, inBuf_ + inOffset_, static_cast<size_t>(bytesLeft_));
    }
    inOffset_ = 0;
  }

  const size_t space = kInBufSize - static_cast<size_t>(bytesLeft_);
  if (space == 0) {
    return true;
  }

  const size_t n = file_.read(inBuf_ + bytesLeft_, space);
  if (n == 0) {
    eof_ = true;
    return false;
  }
  bytesLeft_ += static_cast<int>(n);
  return true;
}

bool Mp3FileAudioSource::decodeNextFrame() {
  if (!file_ || decoder_ == nullptr) {
    return false;
  }

  for (int attempts = 0; attempts < 64; ++attempts) {
    if (bytesLeft_ < MAINBUF_SIZE && !eof_) {
      refillInput();
    }
    if (bytesLeft_ <= 0) {
      return false;
    }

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
      if (info.outputSamps <= 0) {
        continue;
      }
      if (info.samprate > 0) {
        sampleRate_ = static_cast<uint32_t>(info.samprate);
      }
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
      if (eof_ || !refillInput()) {
        return false;
      }
      continue;
    }

    if (bytesLeft_ > 0) {
      ++inOffset_;
      --bytesLeft_;
    }
  }

  return false;
}

size_t Mp3FileAudioSource::readFrames(int16_t* stereoOut, size_t maxFrames) {
  if (!ready_ || stereoOut == nullptr || maxFrames == 0) {
    return 0;
  }

  size_t written = 0;
  while (written < maxFrames) {
    if (decodedReadPos_ >= decodedFrames_) {
      if (!decodeNextFrame()) {
        break;
      }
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
