#include "ffmpeg_source.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

#include <cstring>
#include <vector>

namespace huysync::sources {
namespace {

struct FormatCloser {
  void operator()(AVFormatContext* c) const noexcept { avformat_close_input(&c); }
};
struct CodecFree {
  void operator()(AVCodecContext* c) const noexcept { avcodec_free_context(&c); }
};
struct SwrFree {
  void operator()(SwrContext* c) const noexcept { swr_free(&c); }
};
struct PacketFree {
  void operator()(AVPacket* p) const noexcept { av_packet_free(&p); }
};
struct FrameFree {
  void operator()(AVFrame* f) const noexcept { av_frame_free(&f); }
};

Error av_error(const char* what, int code) {
  char buf[AV_ERROR_MAX_STRING_SIZE] = {};
  av_strerror(code, buf, sizeof(buf));
  return Error{ErrorCode::kUnsupported, std::string(what) + ": " + buf};
}

class FfmpegSource final : public source::AudioSource {
 public:
  Status init(const std::string& path) {
    AVFormatContext* raw = nullptr;
    if (int e = avformat_open_input(&raw, path.c_str(), nullptr, nullptr); e < 0) return av_error("open", e);
    fmt_.reset(raw);
    if (int e = avformat_find_stream_info(fmt_.get(), nullptr); e < 0) return av_error("stream info", e);
    const AVCodec* codec = nullptr;
    stream_ = av_find_best_stream(fmt_.get(), AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (stream_ < 0 || codec == nullptr) return Error{ErrorCode::kUnsupported, "no audio stream"};
    dec_.reset(avcodec_alloc_context3(codec));
    avcodec_parameters_to_context(dec_.get(), fmt_->streams[stream_]->codecpar);
    if (int e = avcodec_open2(dec_.get(), codec, nullptr); e < 0) return av_error("decoder", e);
    // Mono stays mono (the ingest worker duplicates it at full level, like every other source); anything
    // wider is mixed down to stereo by libswresample.
    const bool mono = dec_->ch_layout.nb_channels == 1;
    channels_ = mono ? 1U : 2U;
    AVChannelLayout out_layout =
        mono ? AVChannelLayout(AV_CHANNEL_LAYOUT_MONO) : AVChannelLayout(AV_CHANNEL_LAYOUT_STEREO);
    SwrContext* swr = nullptr;
    if (int e = swr_alloc_set_opts2(&swr, &out_layout, AV_SAMPLE_FMT_FLT, 48000, &dec_->ch_layout,
                                    dec_->sample_fmt, dec_->sample_rate, 0, nullptr);
        e < 0) {
      return av_error("resampler", e);
    }
    swr_.reset(swr);
    if (int e = swr_init(swr_.get()); e < 0) return av_error("resampler init", e);
    pkt_.reset(av_packet_alloc());
    frame_.reset(av_frame_alloc());
    info_.name = path;
    info_.format = timeline::AudioFormat{kInternalRate, channels_, timeline::SampleFormat::kF32};
    info_.clock = source::SourceClock::kPulled;
    return ok_status();
  }

  [[nodiscard]] const source::SourceInfo& info() const noexcept override { return info_; }

  Result<source::SourceRead> read(std::span<std::byte> dst, Duration) override {
    source::SourceRead r;
    while (pending_.size() - off_ < dst.size() && !eof_) decode_more();
    const std::size_t take = std::min(dst.size(), pending_.size() - off_);
    if (take > 0) std::memcpy(dst.data(), pending_.data() + off_, take);
    off_ += take;
    if (off_ == pending_.size()) {
      pending_.clear();
      off_ = 0;
    }
    r.bytes = take;
    r.end_of_stream = eof_ && pending_.size() == off_;
    return r;
  }

 private:
  void convert(const AVFrame* f) {
    const int max_out = swr_get_out_samples(swr_.get(), f != nullptr ? f->nb_samples : 0);
    if (max_out <= 0) return;
    const std::size_t bpf = 4U * channels_;
    std::vector<std::byte> buf(static_cast<std::size_t>(max_out) * bpf);
    auto* out = reinterpret_cast<std::uint8_t*>(buf.data());
    const int n = swr_convert(swr_.get(), &out, max_out,
                              f != nullptr ? const_cast<const std::uint8_t**>(f->extended_data) : nullptr,
                              f != nullptr ? f->nb_samples : 0);
    if (n > 0)
      pending_.insert(pending_.end(), buf.begin(),
                      buf.begin() + static_cast<std::ptrdiff_t>(n * static_cast<int>(bpf)));
  }

  void decode_more() {
    while (avcodec_receive_frame(dec_.get(), frame_.get()) == 0) {
      convert(frame_.get());
      return;
    }
    const int e = av_read_frame(fmt_.get(), pkt_.get());
    if (e < 0) {
      avcodec_send_packet(dec_.get(), nullptr);
      while (avcodec_receive_frame(dec_.get(), frame_.get()) == 0) convert(frame_.get());
      convert(nullptr);  // flush the resampler
      eof_ = true;
      return;
    }
    if (pkt_->stream_index == stream_) avcodec_send_packet(dec_.get(), pkt_.get());
    av_packet_unref(pkt_.get());
  }

  std::unique_ptr<AVFormatContext, FormatCloser> fmt_;
  std::unique_ptr<AVCodecContext, CodecFree> dec_;
  std::unique_ptr<SwrContext, SwrFree> swr_;
  std::unique_ptr<AVPacket, PacketFree> pkt_;
  std::unique_ptr<AVFrame, FrameFree> frame_;
  int stream_ = -1;
  std::uint32_t channels_ = 2;
  bool eof_ = false;
  source::SourceInfo info_;
  std::vector<std::byte> pending_;
  std::size_t off_ = 0;
};

}  // namespace

Result<std::unique_ptr<source::AudioSource>> open_ffmpeg_source(const std::string& path) {
  auto s = std::make_unique<FfmpegSource>();
  if (auto st = s->init(path); !st) return st.error();
  return std::unique_ptr<source::AudioSource>(std::move(s));
}

}  // namespace huysync::sources
