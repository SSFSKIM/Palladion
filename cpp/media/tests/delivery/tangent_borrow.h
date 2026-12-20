// Private one-thread FFV1 arm. Painter gets only an exclusive synchronous
// borrow of a strided surface. The encoder may retain the submitted backing;
// pixel pointers do not survive a call to make_writable.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string_view>
#include <sys/resource.h>
#include <unistd.h>

#include "palladion/ir/hash.h"
#include "tangent_sparse.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace tangent_borrow {
constexpr int width = 1920, height = 1080, pitch = 4*width;
constexpr int64_t picture = int64_t(pitch)*height;
constexpr AVRational rate{30, 1}, tick{1, 30}, ms{1, 1000};

inline void check(bool ok, const char* why) {
  if (!ok) throw std::runtime_error(why);
}
inline void av(int rc) {
  if (rc >= 0) return;
  char error[AV_ERROR_MAX_STRING_SIZE]{};
  av_strerror(rc, error, sizeof(error));
  throw std::runtime_error(error);
}

class Writer {
  AVFormatContext* mux = nullptr;
  AVCodecContext* codec = nullptr;
  AVFrame *frame = nullptr, *pin = nullptr;
  AVPacket* packet = nullptr;
  std::unique_ptr<tangent_sparse::Painter> painter = std::make_unique<tangent_sparse::Painter>(
      std::getenv("PLD_TANGENT_UNDO") ? 131072 : 0);
  bool control = false;
  int limit = 0, count = 0, copies = 0, resets = 0, padded = 0;
  size_t peak = 0, live = 0, packet_peak = 0;
  int64_t payload = 0;
  palladion::ir::Hash held{};
  no_view_fold::RGB last{};

  static palladion::ir::Hash fingerprint(const AVFrame* f) {
    // Control only. Row padding is initialized before the paint.
    return palladion::ir::blake3(std::span<const uint8_t>(f->data[0], size_t(height)*f->linesize[0]));
  }

 public:
  Writer() = default;
  Writer(const Writer&) = delete;
  Writer& operator=(const Writer&) = delete;
  ~Writer() {
    if (mux && mux->pb) avio_closep(&mux->pb);
    avformat_free_context(mux);
    av_packet_free(&packet);
    av_frame_free(&pin);
    av_frame_free(&frame);
    avcodec_free_context(&codec);
  }

  void open(const char* path, std::string_view mode, int length) {
    control = mode == "control";
    limit = length;
    check(control ? length == 12 : mode == "repair" && length == 60, "wrong arm/length");
    int fd = ::open(path, O_WRONLY|O_CREAT|O_EXCL, 0600);
    check(fd >= 0 && ::close(fd) == 0, "need new private file");
    const auto* encoder = avcodec_find_encoder(AV_CODEC_ID_FFV1);
    check(encoder, "no FFV1");
    codec = avcodec_alloc_context3(encoder);
    frame = av_frame_alloc();
    packet = av_packet_alloc();
    av(avformat_alloc_output_context2(&mux, nullptr, "matroska", path));
    AVStream* stream = avformat_new_stream(mux, nullptr);
    check(codec && frame && packet && stream, "allocation");
    codec->width = frame->width = width;
    codec->height = frame->height = height;
    codec->pix_fmt = AV_PIX_FMT_BGRA;
    frame->format = codec->pix_fmt;
    codec->time_base = tick;
    codec->framerate = rate;
    codec->thread_count = 1;
    codec->level = 3;
    codec->field_order = AV_FIELD_PROGRESSIVE;
    codec->sample_aspect_ratio = frame->sample_aspect_ratio = AVRational{0, 1};
    codec->color_primaries = frame->color_primaries = AVCOL_PRI_BT709;
    codec->color_trc = frame->color_trc = AVCOL_TRC_IEC61966_2_1;
    codec->colorspace = frame->colorspace = AVCOL_SPC_RGB;
    codec->color_range = frame->color_range = AVCOL_RANGE_JPEG;
    codec->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    av(avcodec_open2(codec, encoder, nullptr));
    av(avcodec_parameters_from_context(stream->codecpar, codec));
    stream->sample_aspect_ratio = codec->sample_aspect_ratio;
    stream->time_base = tick;
    stream->avg_frame_rate = rate;
    av(avio_open(&mux->pb, path, AVIO_FLAG_WRITE));
    av(avformat_write_header(mux, nullptr));
    check(!av_cmp_q(stream->time_base, ms), "unexpected time base");
    av(av_frame_get_buffer(frame, control ? 1024 : 0));
    check(!control || frame->linesize[0] > pitch, "need padded stride control");
  }

  bool reusable(std::string_view key, const no_view_fold::RGB& bg) const {
    return count && !(control && count==9) && painter->reusable(key,bg);
  }

  void submit(int index, std::string_view key, const palladion::render::tier0::StripBuffer* strips,
              const no_view_fold::RGB& bg) {
    check(index == count && count < limit, "nonconsecutive submission");
    const bool reset = !count || bg != last || (control && count == 9);
    if (!av_frame_is_writable(frame)) {
      ++copies;
      av(av_frame_make_writable(frame)); // copies pixels; not a loss of history
    }
    auto* data = frame->data[0];
    const int stride = frame->linesize[0];
    check(av_frame_is_writable(frame) && frame->buf[0] && data && stride >= pitch, "invalid borrow");
    check(!pin || pin->data[0] != data, "shared pixel mutation");
    peak = std::max(peak, frame->buf[0]->size);
    live = std::max(live, frame->buf[0]->size + (pin ? pin->buf[0]->size : 0));
    if (control) {
      padded += stride > pitch;
      for (int y=0; y<height; ++y) {
        if (reset) std::memset(data + y*stride, 0x5a, pitch);
        std::memset(data + y*stride + pitch, 0xc7, stride-pitch);
      }
    }
    if (strips) painter->paint(*strips, bg, data, stride, reset, key);
    else {
      check(!reset, "reuse without canvas");
      painter->revisit(key,bg,data,stride);
    }
    last = bg;
    resets += reset;
    if (control) {
      for (int y=0; y<height; ++y)
        check(std::all_of(data+y*stride+pitch, data+(y+1)*stride,
                          [](uint8_t x) { return x == 0xc7; }), "row padding overwritten");
    }
    frame->pts = count;
    frame->duration = 1;
    av(avcodec_send_frame(codec, frame));
    av(avcodec_receive_packet(codec, packet));
    check(packet->buf && packet->size > 0 && packet->pts == count && packet->dts == count &&
          bool(packet->flags & AV_PKT_FLAG_KEY) == (count % 12 == 0), "FFV1 packet");
    packet_peak = std::max(packet_peak, packet->buf->size);
    payload += packet->size;
    // Local 30 Hz ticks. Both lengths are whole multiples of 12, so
    // the last rounded nominal duration agrees with the true end.
    packet->duration = 1;
    av_packet_rescale_ts(packet, tick, ms);
    check(packet->pts == (1000*count+15)/30 && packet->dts == packet->pts, "rescale");
    av(av_write_frame(mux, packet));
    av_packet_unref(packet);
    if (control && count == 6) {
      pin = av_frame_clone(frame);
      check(pin && pin->data[0] == data && !av_frame_is_writable(frame), "failed to retain frame");
      held = fingerprint(pin);
    }
    ++count;
  }

  void finish() {
    check(count == limit, "incomplete movie");
    av(avcodec_send_frame(codec, nullptr));
    check(avcodec_receive_packet(codec, packet) == AVERROR_EOF, "undrained encoder");
    av(av_write_trailer(mux));
    avio_flush(mux->pb);
    av(mux->pb->error);
    const auto written = mux->pb->bytes_written;
    av(avio_closep(&mux->pb));
    if (control)
      check(pin && pin->pts == 6 && copies && padded && resets >= 2 && held == fingerprint(pin),
            "pinned frame changed or control not exercised");
    rusage usage{};
    check(!getrusage(RUSAGE_SELF, &usage), "rusage");
    painter->report(std::cerr);
    std::cerr << "\narm=" << (control ? "control" : "repair") << " submitted=" << count
              << " reset=" << resets << " padded_control=" << padded << " cow=" << copies
              << " cow_active_B=" << picture*copies << " frame_buf_peak_B=" << peak
              << " writer_and_pin_peak_B=" << live << " packet_buf_peak_B=" << packet_peak
              << " painter_object_B=" << sizeof(*painter) << " process_peak_KiB=" << usage.ru_maxrss
              << " raw_pipe_B=0 codec_in_B=" << picture*count << " payload_B=" << payload
              << " avio_B=" << written << '\n';
  }
};
}  // namespace tangent_borrow
