#include "audio_import.h"

namespace huxerui::media::detail {
namespace {

constexpr auto Invalid = ContainerErrorCode::InvalidData;
constexpr auto Unsupported = ContainerErrorCode::Unsupported;
constexpr std::array AacRates{96000u, 88200u, 64000u, 48000u, 44100u, 32000u, 24000u,
                              22050u, 16000u, 12000u, 11025u, 8000u, 7350u};
constexpr std::array AacChannels{0u, 1u, 2u, 3u, 4u, 5u, 6u, 8u, 0u, 0u, 0u, 7u, 8u, 24u, 8u};
constexpr std::array Ac3Rates{48000u, 44100u, 32000u};
constexpr std::array Ac3Channels{2u, 1u, 2u, 3u, 3u, 4u, 4u, 5u};

class AudioBits {
public:
  explicit AudioBits(ByteView bytes) : bytes_(bytes) {}
  std::size_t Remaining() const { return bytes_.size() * 8 - position_; }
  void Skip(std::size_t count) {
    if (count > Remaining()) Fail(Invalid, "Truncated audio configuration or sync frame header");
    position_ += count;
  }
  unsigned Read(unsigned count) {
    auto bit = position_;
    Skip(count);
    unsigned value = 0;
    for (; bit < position_; ++bit)
      value = (value << 1) | ((std::to_integer<unsigned>(bytes_[bit / 8]) >> (7 - bit % 8)) & 1);
    return value;
  }
  void Align() { Skip((8 - position_ % 8) % 8); }
private:
  ByteView bytes_;
  std::size_t position_ = 0;
};

unsigned AacObject(AudioBits& bits) {
  const auto type = bits.Read(5);
  return type == 31 ? 32 + bits.Read(6) : type;
}

unsigned AacRate(AudioBits& bits) {
  const auto index = bits.Read(4);
  const auto rate = index == 15 ? bits.Read(24) : index < AacRates.size() ? AacRates[index] : 0;
  if (!rate) Fail(Invalid, "Invalid AAC sampling frequency");
  return rate;
}

unsigned ProgramChannels(AudioBits& bits) {
  bits.Skip(10);
  const auto front = bits.Read(4), side = bits.Read(4), back = bits.Read(4);
  const auto lfe = bits.Read(2), associated = bits.Read(3), coupling = bits.Read(4);
  if (bits.Read(1)) bits.Skip(4);
  if (bits.Read(1)) bits.Skip(4);
  if (bits.Read(1)) bits.Skip(3);
  auto channels = lfe;
  for (unsigned i = 0; i < front + side + back; ++i) {
    channels += 1 + bits.Read(1);
    bits.Skip(4);
  }
  bits.Skip(4 * (lfe + associated) + 5 * coupling);
  bits.Align();
  bits.Skip(8 * bits.Read(8));
  return channels;
}

AudioSyncFrame ReadDolbyFrame(CodecId codec, ByteView bytes) {
  if (Number<std::uint16_t>(bytes) != 0x0b77) Fail(Invalid, "Invalid AC-3 or E-AC-3 sync word");
  const auto bsid = Number<std::uint8_t>(bytes, 5) >> 3;
  AudioBits bits(bytes.subspan(2));
  if (codec == CodecId::Eac3 && bsid > 10 && bsid <= 16) {
    const auto type = bits.Read(2);
    if (type == 3) Fail(Invalid, "Invalid E-AC-3 stream type");
    bits.Skip(3);
    const auto size = 2 * (bits.Read(11) + 1);
    if (size < 7) Fail(Invalid, "Invalid E-AC-3 sync frame size");
    const auto code = bits.Read(2);
    const auto blocks = bits.Read(2);
    if (code == 3 && blocks == 3) Fail(Invalid, "Invalid E-AC-3 sample rate");
    constexpr std::array counts{1u, 2u, 3u, 6u};
    return {{256 * (code == 3 ? 6 : counts[blocks]), code == 3 ? Ac3Rates[blocks] / 2 : Ac3Rates[code]},
            size, 0, type == 1};
  }
  if (codec != CodecId::Ac3 || bsid > 10) Fail(Unsupported, "Unexpected Dolby sync frame format");
  bits.Skip(16);
  const auto rate = bits.Read(2), size = bits.Read(6);
  if (rate == 3 || size >= 38) Fail(Invalid, "Invalid AC-3 rate or frame size");
  constexpr std::array bitrates{32u, 40u, 48u, 56u, 64u, 80u, 96u, 112u, 128u, 160u,
                                192u, 224u, 256u, 320u, 384u, 448u, 512u, 576u, 640u};
  const auto bitrate = bitrates[size / 2];
  const auto bytes_per_frame = rate == 0 ? 4 * bitrate : rate == 1 ? 2 * (320 * bitrate / 147 + size % 2) : 6 * bitrate;
  bits.Skip(8);
  const auto mode = bits.Read(3);
  if ((mode & 1) && mode != 1) bits.Skip(2);
  if (mode & 4) bits.Skip(2);
  if (mode == 2) bits.Skip(2);
  return {{1536, Ac3Rates[rate] >> (bsid > 8 ? bsid - 8 : 0)}, bytes_per_frame,
          Ac3Channels[mode] + bits.Read(1)};
}

AudioSyncFrame ReadDtsFrame(ByteView bytes) {
  const auto marker = Number<std::uint32_t>(bytes);
  if (marker != 0x7ffe8001 && marker != 0xfe7f0180)
    Fail(Unsupported, "DTS import requires a 16-bit DTS Core sync frame");
  std::array<std::byte, 12> header;
  const auto swap = marker == 0xfe7f0180 ? 1u : 0u;
  for (std::size_t i = 0; i < header.size(); ++i) header[i] = Slice(bytes, i ^ swap, 1).front();
  AudioBits bits(ByteView(header).subspan(4));
  bits.Skip(7);
  const auto samples = 32 * (bits.Read(7) + 1);
  auto size = bits.Read(14) + 1;
  const auto mode = bits.Read(6), rate = bits.Read(4);
  constexpr std::array rates{0u, 8000u, 16000u, 32000u, 0u, 0u, 11025u, 22050u,
                             44100u, 0u, 0u, 12000u, 24000u, 48000u, 96000u, 192000u};
  constexpr std::array channels{1u, 2u, 2u, 2u, 2u, 3u, 3u, 4u, 4u, 5u, 6u, 6u, 6u, 7u, 8u, 8u};
  if (!rates[rate] || size < 96) Fail(Invalid, "Invalid DTS Core sample rate or frame size");
  bits.Skip(15);
  const auto lfe = bits.Read(2);
  if (swap && size % 2) ++size;
  return {{samples, rates[rate]}, size, mode < channels.size() ? channels[mode] + (lfe != 0) : 0};
}
} // namespace

AacStreamInfo ReadAacStreamInfo(ByteView config) {
  AudioBits bits(config);
  auto object = AacObject(bits);
  const auto clock = AacRate(bits);
  const auto channel_config = bits.Read(4);
  AacStreamInfo stream{clock, channel_config < AacChannels.size() ? AacChannels[channel_config] : 0};
  const bool extended = object == 5 || object == 29;
  bool ps = object == 29;
  if (extended) {
    stream.rate = AacRate(bits);
    object = AacObject(bits);
  }
  if (object >= 1 && object <= 4) {
    stream.frame_duration = MediaTimestamp{bits.Read(1) ? 960 : 1024, clock};
    if (bits.Read(1)) bits.Skip(14);
    const auto extension_flag = bits.Read(1);
    if (!channel_config) stream.channels = ProgramChannels(bits);
    if (extension_flag) bits.Skip(1);
    if (!extended && bits.Remaining() >= 16 && bits.Read(11) == 0x2b7 && AacObject(bits) == 5 && bits.Read(1)) {
      stream.rate = AacRate(bits);
      ps = bits.Remaining() >= 12 && bits.Read(11) == 0x548 && bits.Read(1);
    }
  }
  if (ps && stream.channels == 1) stream.channels = 2;
  return stream;
}

AdtsFrame ReadAdtsFrame(ByteView bytes) {
  const auto first = Number<std::uint16_t>(bytes);
  if ((first & 0xfff6) != 0xfff0) Fail(Invalid, "Invalid ADTS synchronization or layer");
  if (Number<std::uint8_t>(bytes, 6) & 3) Fail(Unsupported, "ADTS requires one raw block per frame");
  const auto coding = Number<std::uint16_t>(bytes, 2);
  const auto object = (coding >> 14) + 1;
  const auto rate_index = (coding >> 10) & 15;
  const auto channels = (coding >> 6) & 7;
  if (rate_index >= AacRates.size()) Fail(Invalid, "Invalid ADTS sampling frequency");
  const auto size = (Number<std::uint32_t>(bytes, 2) >> 5) & 0x1fff;
  const auto header_size = first & 1 ? 7u : 9u;
  if (size <= header_size) Fail(Invalid, "ADTS frame has no payload");
  MediaSampleDescription description{.codec = CodecId::Aac, .sample_rate = AacRates[rate_index]};
  // A channel configuration of zero depends on the program configuration in the access unit.
  if (channels) {
    description.channel_count = AacChannels[channels];
    Put<std::uint16_t>(description.initialization_data,
        static_cast<std::uint16_t>((object << 11) | (rate_index << 7) | (channels << 3)));
  }
  return {std::move(description), {1024, AacRates[rate_index]}, size, header_size};
}

ContainerPacket MakeAdtsPacket(BufferReference frame, const AdtsFrame& header, std::uint32_t track_id,
                               std::uint32_t description, MediaTimestamp pts, MediaTimestamp dts) {
  return {track_id, frame.Slice(header.header_size, header.size - header.header_size), pts, dts,
          header.duration, true, {}, description, {}, frame.Slice(0, header.header_size)};
}

AudioSyncFrame ReadAudioSyncFrame(CodecId codec, ByteView bytes) {
  return codec == CodecId::Dts ? ReadDtsFrame(bytes) : ReadDolbyFrame(codec, bytes);
}

} // namespace huxerui::media::detail
