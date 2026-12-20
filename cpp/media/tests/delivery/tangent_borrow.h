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
#include <map>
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
  bool control = false, bank = false, singletons = false;
  int starts = 0;
  // Private bank scope: the current run, verified profile and one
  // package pair. A stored packet always starts a new FFV1 history.
  struct Release {
    void operator()(AVPacket* p) const { av_packet_free(&p); }
  };
  std::map<std::string, std::unique_ptr<AVPacket, Release>> entries;
  std::string pending;
  int sent = 0, seeded = 0;
  size_t retained = 0, bank_payload = 0;

  void remember(const std::string& key) {
    check(key.size() == 64 && packet->buf && packet->size > 0 && !packet->side_data_elems &&
          packet->flags == AV_PKT_FLAG_KEY, "not an independent packet candidate");
    // Encoders may expose allocation capacity far above the compressed
    // size. Charge one tight compressed copy instead of pinning that pool.
    check(entries.size() < 32 && size_t(packet->size)+AV_INPUT_BUFFER_PADDING_SIZE <= (4u<<20)-retained,
          "packet budget");
    std::unique_ptr<AVPacket, Release> copy(av_packet_alloc());
    check(bool(copy), "packet allocation");
    av(av_new_packet(copy.get(), packet->size));
    std::memcpy(copy->data, packet->data, packet->size);
    copy->flags = AV_PKT_FLAG_KEY;
    retained += copy->buf->size;
    check(retained <= (4u<<20) && entries.emplace(key, std::move(copy)).second, "duplicate or oversized packet");
    bank_payload += packet->size;
  }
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
    bank = mode == "bank";
    limit = length;
    check(control ? length == 12 : (mode == "repair" || bank) && length == 60, "wrong arm/length");
    int fd = ::open(path, O_WRONLY|O_CREAT|O_EXCL, 0600);
    check(fd >= 0 && ::close(fd) == 0, "need new private file");
    frame = av_frame_alloc();
    packet = av_packet_alloc();
    av(avformat_alloc_output_context2(&mux, nullptr, "matroska", path));
    check(frame && packet && avformat_new_stream(mux, nullptr), "allocation");
    start();
    av(avio_open(&mux->pb, path, AVIO_FLAG_WRITE));
    if (!bank) header();
    av(av_frame_get_buffer(frame, control ? 1024 : 0));
    check(!control || frame->linesize[0] > pitch, "need padded stride control");
  }

  void start() {
    const auto* encoder = avcodec_find_encoder(AV_CODEC_ID_FFV1);
    check(encoder, "no FFV1");
    codec = avcodec_alloc_context3(encoder);
    check(codec, "codec allocation");
    codec->width = frame->width = width;
    codec->height = frame->height = height;
    codec->pix_fmt = AV_PIX_FMT_BGRA;
    frame->format = codec->pix_fmt;
    codec->time_base = tick;
    codec->framerate = rate;
    codec->thread_count = 1;
    codec->level = 3;
    if (bank && !singletons) codec->gop_size = 1;
    codec->field_order = AV_FIELD_PROGRESSIVE;
    codec->sample_aspect_ratio = frame->sample_aspect_ratio = AVRational{0, 1};
    codec->color_primaries = frame->color_primaries = AVCOL_PRI_BT709;
    codec->color_trc = frame->color_trc = AVCOL_TRC_IEC61966_2_1;
    codec->colorspace = frame->colorspace = AVCOL_SPC_RGB;
    codec->color_range = frame->color_range = AVCOL_RANGE_JPEG;
    codec->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    av(avcodec_open2(codec, encoder, nullptr));
    ++starts;
  }

  void header() {
    AVStream* stream = mux->streams[0];
    av(avcodec_parameters_from_context(stream->codecpar, codec));
    stream->sample_aspect_ratio = codec->sample_aspect_ratio;
    stream->time_base = tick;
    stream->avg_frame_rate = rate;
    av(avformat_write_header(mux, nullptr));
    check(!av_cmp_q(stream->time_base, ms), "unexpected time base");
  }

  bool same_private(const AVCodecParameters* c) const {
    return c->extradata_size > 0 && c->extradata_size == codec->extradata_size &&
           !std::memcmp(c->extradata, codec->extradata, c->extradata_size);
  }

  void seed(const char* path) {
    check(bank && !count && entries.empty(), "seed phase");
    AVFormatContext* input = nullptr;
    av(avformat_open_input(&input, path, av_find_input_format("matroska"), nullptr));
    auto close = [](AVFormatContext* p) { avformat_close_input(&p); };
    std::unique_ptr<AVFormatContext, decltype(close)> guard(input, close);
    check(input->nb_streams == 1, "donor tracks");
    const auto* s = input->streams[0];
    const auto* c = s->codecpar;
    // Never patch a configuration record. If all-intra signals a
    // different profile, take one independently started stock G12
    // packet per miss instead. Charge even the unsuccessful setup.
    if (!same_private(c)) {
      std::cerr << "G1 incompatible: testing independent stock singleton sessions\n";
      singletons = true;
      avcodec_free_context(&codec);
      start();
    }
    check(same_private(c), "no compatible independent packet profile");
    header();
    const auto* dst = mux->streams[0]->codecpar;
    std::cerr << "donor_private_B=" << c->extradata_size << " bank_private_B=" << dst->extradata_size << '\n';
    check(!av_cmp_q(s->time_base, ms) && !av_cmp_q(s->avg_frame_rate, rate) &&
          c->codec_id == AV_CODEC_ID_FFV1 && c->width == width && c->height == height &&
          c->field_order == dst->field_order && c->color_range == dst->color_range &&
          c->color_space == dst->color_space && c->color_primaries == dst->color_primaries &&
          c->color_trc == dst->color_trc && c->extradata_size > 0 &&
          c->extradata_size == dst->extradata_size &&
          !std::memcmp(c->extradata, dst->extradata, c->extradata_size), "incompatible donor");
    // The planner supplies a key only at the chosen restart for
    // each reusable key. Read through the entire donor once.
    for (int i=0; i<240; ++i) {
      std::string key;
      check(bool(std::getline(std::cin, key)), "missing seed selection");
      av(av_read_frame(input, packet));
      check(!packet->stream_index && packet->pts == (1000*i+15)/30 && packet->pts == packet->dts &&
            packet->flags == (i%12 ? 0 : AV_PKT_FLAG_KEY), "donor clock or key");
      if (key != "-") remember(key);
      av_packet_unref(packet);
    }
    check(av_read_frame(input, packet) == AVERROR_EOF && !input->pb->error, "extra donor data");
    seeded = int(entries.size());
  }

  bool replay(int index, const std::string& key) {
    check(bank && index == count && count < limit && pending.empty(), "bank position");
    auto hit = entries.find(key);
    if (hit == entries.end()) {
      pending = key;
      return false;
    }
    // A packet hit never mutates the sparse painter or its backing.
    // The next miss still starts from the last *painted* support.
    av(av_packet_ref(packet, hit->second.get()));
    packet->pts = packet->dts = (1000*count+15)/30;
    packet->duration = 33;
    packet->pos = -1;
    payload += packet->size;
    av(av_write_frame(mux, packet));
    av_packet_unref(packet);
    ++count;
    return true;
  }

  bool reusable(std::string_view key, const no_view_fold::RGB& bg) const {
    return count && !(control && count==9) && painter->reusable(key,bg);
  }

  void submit(int index, std::string_view key, const palladion::render::tier0::StripBuffer* strips,
              const no_view_fold::RGB& bg) {
    check(index == count && count < limit, "nonconsecutive submission");
    if (singletons && sent) {
      av(avcodec_send_frame(codec, nullptr));
      check(avcodec_receive_packet(codec, packet) == AVERROR_EOF, "undrained singleton");
      avcodec_free_context(&codec);
      start();
      check(same_private(mux->streams[0]->codecpar), "singleton profile changed");
    }
    const bool reset = !sent || bg != last || (control && count == 9);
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
    ++sent;
    av(avcodec_receive_packet(codec, packet));
    check(packet->buf && packet->size > 0 && packet->pts == count && packet->dts == count &&
          bool(packet->flags & AV_PKT_FLAG_KEY) == (bank || count % 12 == 0), "FFV1 packet");
    if (bank) {
      remember(pending);
      pending.clear();
    }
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
    check(count == limit && pending.empty() && (bank ? sent + seeded == int(entries.size()) : count == sent),
          "incomplete movie");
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
    if (bank) {
      std::cerr << "bank entries=" << entries.size() << " donor_keys=" << seeded
                << " mode=" << (singletons ? "singleton" : "G1") << " codec_opens=" << starts
                << " packet_refs_B=" << retained << " distinct_payload_B=" << bank_payload
                << " packet_hits=" << count-sent << " positions=" << count << '\n';
      std::cout << "bank_submitted=" << sent << '\n';
    }
    std::cerr << "\narm=" << (control ? "control" : bank ? "bank" : "repair") << " submitted=" << sent
              << " reset=" << resets << " padded_control=" << padded << " cow=" << copies
              << " cow_active_B=" << picture*copies << " frame_buf_peak_B=" << peak
              << " writer_and_pin_peak_B=" << live << " packet_buf_peak_B=" << packet_peak
              << " painter_object_B=" << sizeof(*painter) << " process_peak_KiB=" << usage.ru_maxrss
              << " raw_pipe_B=0 codec_in_B=" << picture*sent << " payload_B=" << payload
              << " avio_B=" << written << '\n';
  }
};
}  // namespace tangent_borrow
