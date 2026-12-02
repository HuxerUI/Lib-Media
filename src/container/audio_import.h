#pragma once

#include "container_io.h"

namespace huxerui::media::detail {

struct AacStreamInfo {
  std::uint32_t rate = 0;
  std::uint32_t channels = 0;
  std::optional<MediaTimestamp> frame_duration;
};

AacStreamInfo ReadAacStreamInfo(ByteView config);

struct AdtsFrame {
  MediaSampleDescription description;
  MediaTimestamp duration;
  unsigned size;
  unsigned header_size;
};

AdtsFrame ReadAdtsFrame(ByteView bytes);
ContainerPacket MakeAdtsPacket(BufferReference frame, const AdtsFrame& header, std::uint32_t track_id,
                               std::uint32_t description, MediaTimestamp pts, MediaTimestamp dts);

struct AudioSyncFrame {
  MediaTimestamp duration;
  unsigned size;
  unsigned channels = 0;
  bool dependent = false;
};

AudioSyncFrame ReadAudioSyncFrame(CodecId codec, ByteView bytes);

} // namespace huxerui::media::detail
