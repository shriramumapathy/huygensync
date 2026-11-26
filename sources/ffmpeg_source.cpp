#include "ffmpeg_source.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <cstring>
#include <filesystem>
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
  Status init(const std::string& path, double start_s = 0.0) {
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
    // Media time counts from the file's own start (a stream that starts at 1.4 s, as MPEG-TS often does,
    // still has its first sound at 0). Starting later: seek to the key frame before it, then drop what
    // comes before `start_s` to the sample.
    const AVStream* st = fmt_->streams[stream_];
    time_base_ = av_q2d(st->time_base);
    origin_s_ =
        fmt_->start_time != AV_NOPTS_VALUE ? static_cast<double>(fmt_->start_time) / AV_TIME_BASE : 0.0;
    start_s_ = std::max(0.0, start_s);
    if (start_s_ > 0.0) {
      const auto ts = static_cast<std::int64_t>((origin_s_ + start_s_) * AV_TIME_BASE);
      if (int e = av_seek_frame(fmt_.get(), -1, ts, AVSEEK_FLAG_BACKWARD); e < 0) return av_error("seek", e);
      avcodec_flush_buffers(dec_.get());
    }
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
    // The first frame after a seek: how many samples (at 48 kHz) come before the start, to drop.
    if (f != nullptr && !timed_) {
      timed_ = true;
      const std::int64_t pts = f->best_effort_timestamp;
      if (pts != AV_NOPTS_VALUE) {
        const double t = static_cast<double>(pts) * time_base_ - origin_s_;
        drop_ = static_cast<std::size_t>(std::max(0.0, (start_s_ - t) * 48000.0)) * 4U * channels_;
      }
    }
    const int max_out = swr_get_out_samples(swr_.get(), f != nullptr ? f->nb_samples : 0);
    if (max_out <= 0) return;
    const std::size_t bpf = 4U * channels_;
    std::vector<std::byte> buf(static_cast<std::size_t>(max_out) * bpf);
    auto* out = reinterpret_cast<std::uint8_t*>(buf.data());
    const int n = swr_convert(swr_.get(), &out, max_out,
                              f != nullptr ? const_cast<const std::uint8_t**>(f->extended_data) : nullptr,
                              f != nullptr ? f->nb_samples : 0);
    std::size_t bytes = n > 0 ? static_cast<std::size_t>(n) * bpf : 0;
    std::size_t from = 0;
    if (drop_ > 0) {
      from = std::min(drop_, bytes);
      drop_ -= from;
    }
    if (bytes > from)
      pending_.insert(pending_.end(), buf.begin() + static_cast<std::ptrdiff_t>(from),
                      buf.begin() + static_cast<std::ptrdiff_t>(bytes));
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
  double time_base_ = 0.0;
  double origin_s_ = 0.0;
  double start_s_ = 0.0;
  bool timed_ = false;
  std::size_t drop_ = 0;  // bytes of converted sound before the start, still to drop
  source::SourceInfo info_;
  std::vector<std::byte> pending_;
  std::size_t off_ = 0;
};

}  // namespace

Result<std::unique_ptr<source::AudioSource>> open_ffmpeg_source(const std::string& path, double start_s) {
  auto s = std::make_unique<FfmpegSource>();
  if (auto st = s->init(path, start_s); !st) return st.error();
  return std::unique_ptr<source::AudioSource>(std::move(s));
}

Result<api::MediaInfo> probe_media(const std::string& path) {
  AVFormatContext* raw = nullptr;
  if (int e = avformat_open_input(&raw, path.c_str(), nullptr, nullptr); e < 0) return av_error("open", e);
  std::unique_ptr<AVFormatContext, FormatCloser> fmt(raw);
  if (int e = avformat_find_stream_info(fmt.get(), nullptr); e < 0) return av_error("stream info", e);
  api::MediaInfo m;
  m.container = fmt->iformat != nullptr && fmt->iformat->name != nullptr ? fmt->iformat->name : "";
  if (fmt->duration != AV_NOPTS_VALUE && fmt->duration > 0)
    m.duration_s = static_cast<double>(fmt->duration) / AV_TIME_BASE;
  if (const int v = av_find_best_stream(fmt.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0); v >= 0) {
    const AVCodecParameters* par = fmt->streams[v]->codecpar;
    // A cover picture in a music file is a "video" stream of one frame: that is not a film.
    if ((fmt->streams[v]->disposition & AV_DISPOSITION_ATTACHED_PIC) == 0) {
      m.video_codec = avcodec_get_name(par->codec_id);
      m.width = par->width;
      m.height = par->height;
    }
  }
  if (const int a = av_find_best_stream(fmt.get(), AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0); a >= 0)
    m.audio_codec = avcodec_get_name(fmt->streams[a]->codecpar->codec_id);
  // Some files do not say how long they are (a browser's recording, a stream saved to disk): read the
  // packets' times near the end (the last 4 MB, else up to 256 MB from the start) to find out.
  if (m.duration_s <= 0.0 && fmt->pb != nullptr) {
    const std::int64_t size = avio_size(fmt->pb);
    const double origin =
        fmt->start_time != AV_NOPTS_VALUE ? static_cast<double>(fmt->start_time) / AV_TIME_BASE : 0.0;
    const auto scan = [&](std::int64_t from) {
      if (avio_seek(fmt->pb, from, SEEK_SET) < 0) return 0.0;
      avformat_flush(fmt.get());
      std::unique_ptr<AVPacket, PacketFree> pkt(av_packet_alloc());
      double end = 0.0;
      std::int64_t read = 0;
      while (av_read_frame(fmt.get(), pkt.get()) >= 0 && read < (256LL << 20)) {
        read += pkt->size;
        const AVStream* st = fmt->streams[pkt->stream_index];
        if (pkt->pts != AV_NOPTS_VALUE) {
          const double t = static_cast<double>(pkt->pts + std::max<std::int64_t>(pkt->duration, 0)) *
                           av_q2d(st->time_base);
          end = std::max(end, t - origin);
        }
        av_packet_unref(pkt.get());
      }
      return end;
    };
    if (size > 0) {
      double end = size > (4LL << 20) ? scan(size - (4LL << 20)) : 0.0;
      if (end <= 0.0) end = scan(0);
      m.duration_s = end;
    }
  }
  if (const AVDictionaryEntry* t = av_dict_get(fmt->metadata, "title", nullptr, 0);
      t != nullptr && t->value[0])
    m.title = t->value;
  if (m.title.empty()) m.title = std::filesystem::path(path).stem().string();
  return m;
}

namespace {
class FfmpegMediaReader final : public api::MediaReader {
 public:
  Result<api::MediaInfo> probe(const std::string& path) override { return probe_media(path); }
  Result<std::unique_ptr<source::AudioSource>> open_audio(const std::string& path, double start_s) override {
    return open_ffmpeg_source(path, start_s);
  }
};
}  // namespace

std::unique_ptr<api::MediaReader> make_media_reader() { return std::make_unique<FfmpegMediaReader>(); }

}  // namespace huysync::sources
