// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <SDL3/SDL.h>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#define STB_VORBIS_HEADER_ONLY
#include "third_party/stb_vorbis.cpp"
#undef STB_VORBIS_HEADER_ONLY

namespace JStarsCustomBgm {

inline bool trace_bgm{};

class Audio {
public:
    Audio() = default;
    ~Audio() { Shutdown(); }
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    static bool Supports(const std::filesystem::path& path) { return GetFormat(path) != Format::Unsupported; }

    bool Play(std::filesystem::path path) {
        if (!path.is_absolute() || !Supports(path)) {
            Stop();
            return false;
        }
        std::scoped_lock lock(mutex_);
        if (shutdown_) return false;
        if (!worker_.joinable()) {
            try {
                worker_ = std::thread(&Audio::Run, this);
            } catch (const std::system_error&) {
                return false;
            }
        }
        path_ = std::move(path);
        ++revision_;
        wake_.notify_one();
        return true;
    }

    void Stop() {
        std::scoped_lock lock(mutex_);
        if (path_.empty()) return;
        path_.clear();
        ++revision_;
        wake_.notify_one();
    }

    void Shutdown() {
        {
            std::scoped_lock lock(mutex_);
            shutdown_ = true;
            ++revision_;
            wake_.notify_one();
        }
        if (worker_.joinable()) worker_.join();
    }

    bool Ready() const { return Matches(ready_revision_); }
    bool Failed() const { return Matches(failed_revision_); }
    void SetVolume(float gain) {
        gain = std::isfinite(gain) ? std::clamp(gain, 0.f, 1.f) : 1.f;
        if (volume_.load(std::memory_order_relaxed) == gain) return;
        {
            std::scoped_lock lock(mutex_);
            volume_.store(gain, std::memory_order_relaxed);
        }
        wake_.notify_one();
    }

private:
    enum class Format { Unsupported, Mp3, Wav, Ogg };
    static Format GetFormat(const std::filesystem::path& path) {
        auto extension = path.extension().native();
        for (auto& c : extension) {
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        }
        if (extension == std::filesystem::path(".mp3").native()) return Format::Mp3;
        if (extension == std::filesystem::path(".wav").native()) return Format::Wav;
        if (extension == std::filesystem::path(".ogg").native()) return Format::Ogg;
        return Format::Unsupported;
    }

    struct Client {
        const Audio& owner;
        const uint64_t revision;
        const char* stage{"audio detection"};

        bool Current() const { return owner.revision_.load(std::memory_order_acquire) == revision; }
        static int Interrupt(void* context) {
            return !static_cast<const Client*>(context)->Current();
        }
    };

    // Some MP3-tagging tools prepend ID3 to an audio-only MP4. Give the MOV
    // demuxer a local view starting at the container so its offsets stay valid.
    class Mp4Input {
    public:
        ~Mp4Input() {
            if (!io_) return;
            av_freep(&io_->buffer);
            avio_context_free(&io_);
        }

        bool Detect(const std::filesystem::path& path, const Client& client) {
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            const auto end = file.tellg();
            std::array<unsigned char, 12> header{};
            if (end < std::streamoff(header.size())) return false;
            const auto read_header = [&] {
                return bool(file.read(reinterpret_cast<char*>(header.data()), header.size()));
            };
            file.seekg(0);
            if (!read_header()) return false;
            const auto tag = header;
            int64_t tag_end = 0;
            if (header[0] == 'I' && header[1] == 'D' && header[2] == '3') {
                const auto size = TagSize(header.data() + 6, 4, true);
                if (size < 0) return false;
                tag_end = 10 + size;
                offset_ = tag_end + (header[3] == 4 && (header[5] & 0x10) ? 10 : 0);
                if (offset_ > end - std::streamoff(header.size())) return false;
                file.seekg(offset_);
                if (!read_header()) return false;
            }
            if (std::string_view(reinterpret_cast<const char*>(header.data() + 4), 4) != "ftyp")
                return false;
            if (tag_end) reject_ = !TagIsAudioOnly(file, tag[3], tag[5], tag_end, client);
            size_ = static_cast<int64_t>(end) - offset_;
            file.clear();
            file.seekg(offset_);
            if (!file) return false;
            file_ = std::move(file);
            return true;
        }

        AVIOContext* Open() {
            if (reject_) return nullptr;
            constexpr int buffer_size = 32 * 1024;
            auto* buffer = static_cast<unsigned char*>(av_malloc(buffer_size));
            if (!buffer) return nullptr;
            io_ = avio_alloc_context(buffer, buffer_size, 0, this, &Read, nullptr, &Seek);
            if (!io_) av_free(buffer);
            return io_;
        }

    private:
        static int64_t TagSize(const unsigned char* bytes, size_t count, bool synchsafe) {
            int64_t size = 0;
            for (size_t i = 0; i < count; ++i) {
                if (synchsafe && (bytes[i] & 0x80)) return -1;
                size = (size << (synchsafe ? 7 : 8)) | bytes[i];
            }
            return size;
        }

        static bool TagIsAudioOnly(std::ifstream& file, int version, int flags, int64_t end,
                                   const Client& client) {
            // Older whole-tag transformations obscure physical frame boundaries.
            if (version < 2 || version > 4 || (version < 4 && (flags & 0x80)) ||
                (version == 2 && (flags & 0x40))) return false;
            int64_t position = 10;
            std::array<unsigned char,10> frame{};
            if (flags & 0x40) {
                file.seekg(position);
                if (end - position < 4 || !file.read(reinterpret_cast<char*>(frame.data()), 4)) return false;
                const auto size = TagSize(frame.data(), 4, version == 4);
                if (size < (version == 4 ? 4 : 0)) return false;
                position += size + (version == 3 ? 4 : 0);
            }
            const size_t name_size = version == 2 ? 3 : 4;
            const int64_t header_size = version == 2 ? 6 : 10;
            if (position > end) return false;
            while (end - position >= header_size) {
                if (!client.Current()) return false;
                file.seekg(position);
                if (!file.read(reinterpret_cast<char*>(frame.data()), header_size)) return false;
                if (frame[0] == 0) break; // Tag padding.
                const std::string_view name(reinterpret_cast<const char*>(frame.data()), name_size);
                if (name == "APIC" || name == "PIC") return false;
                const auto size = TagSize(frame.data() + name_size, name_size, version == 4);
                position += header_size;
                if (size < 0 || size > end - position) return false;
                position += size;
            }
            return true;
        }

        static int Read(void* opaque, uint8_t* bytes, int length) {
            auto& self = *static_cast<Mp4Input*>(opaque);
            const auto remaining = self.size_ - self.position_;
            if (remaining <= 0) return AVERROR_EOF;
            self.file_.read(reinterpret_cast<char*>(bytes), std::min<int64_t>(length, remaining));
            const auto count = self.file_.gcount();
            self.position_ += count;
            if (count > 0) return static_cast<int>(count);
            return self.file_.eof() ? AVERROR_EOF : AVERROR(EIO);
        }
        static int64_t Seek(void* opaque, int64_t offset, int whence) {
            auto& self = *static_cast<Mp4Input*>(opaque);
            whence &= ~AVSEEK_FORCE;
            if (whence == AVSEEK_SIZE) return self.size_;
            int64_t base = 0;
            switch (whence) {
            case SEEK_SET: break;
            case SEEK_CUR: base = self.position_; break;
            case SEEK_END: base = self.size_; break;
            default: return AVERROR(EINVAL);
            }
            if (offset < -base || offset > self.size_ - base) return AVERROR(EINVAL);
            const auto position = base + offset;
            self.file_.clear();
            self.file_.seekg(self.offset_ + position);
            if (!self.file_) return AVERROR(EIO);
            self.position_ = position;
            return position;
        }

        std::ifstream file_;
        int64_t offset_{}, size_{}, position_{};
        bool reject_{};
        AVIOContext* io_{};
    };

    class Decoder {
    public:
        Decoder() = default;
        Decoder(const Decoder&) = delete;
        Decoder& operator=(const Decoder&) = delete;
        ~Decoder() {
            av_frame_free(&frame_);
            av_packet_free(&packet_);
            swr_free(&resample_);
            avcodec_free_context(&codec_);
            avformat_close_input(&format_);
        }

        bool Open(const std::filesystem::path& path, Client& client) {
            std::error_code error;
            if (!std::filesystem::is_regular_file(path, error) || !client.Current()) return false;
            const bool mp3 = GetFormat(path) == Format::Mp3;
            const bool mp4 = mp3 && mp4_input_.Detect(path, client);
            if (!client.Current()) return false;
            if (trace_bgm) std::fprintf(stderr, "JSTARS_BGM_TRACE container=%s\n", mp4 ? "mp4" : mp3 ? "mp3" : "wav");
            client.stage = "open container";
            const auto input = av_find_input_format(mp4 ? "mov" : mp3 ? "mp3" : "wav");
            if (!input) return false;
            const auto utf8 = path.u8string();
            const std::string filename(reinterpret_cast<const char*>(utf8.data()), utf8.size());
            format_ = avformat_alloc_context();
            if (!format_) return false;
            format_->interrupt_callback = {Client::Interrupt, &client};
            format_->probesize = 1 << 20;
            format_->max_analyze_duration = 2 * AV_TIME_BASE;
            format_->max_streams = 8;
            if (mp4) {
                client.stage = "open MP4 stream or check outer ID3 artwork";
                format_->pb = mp4_input_.Open();
                if (!format_->pb) return false;
                client.stage = "open MP4 container";
                format_->flags |= AVFMT_FLAG_CUSTOM_IO;
                format_->io_open = [](AVFormatContext*, AVIOContext**, const char*, int, AVDictionary**) {
                    return AVERROR(EACCES);
                };
            }
            AVDictionary* options = nullptr;
            if (av_dict_set(&options, "protocol_whitelist", "file", 0) < 0) return false;
            const int opened = avformat_open_input(&format_, mp4 ? nullptr : filename.c_str(), input, &options);
            av_dict_free(&options);
            if (opened < 0) return false;
            client.stage = "MP4 visual stream";
            if (mp4 && HasVisualStream()) return false;
            client.stage = "read audio stream info";
            if (avformat_find_stream_info(format_, nullptr) < 0) return false;
            client.stage = "MP4 visual stream";
            if (mp4 && HasVisualStream()) return false;
            client.stage = "open audio decoder";
            const AVCodec* audio = nullptr;
            audio_stream_ = av_find_best_stream(format_, AVMEDIA_TYPE_AUDIO, -1, -1, &audio, 0);
            if (audio_stream_ < 0 || !audio) return false;
            codec_ = avcodec_alloc_context3(audio);
            if (!codec_ || avcodec_parameters_to_context(codec_, format_->streams[audio_stream_]->codecpar) < 0 ||
                avcodec_open2(codec_, audio, nullptr) < 0) return false;
            if (codec_->sample_rate < 8000 || codec_->sample_rate > 192000 ||
                codec_->ch_layout.nb_channels < 1 || codec_->ch_layout.nb_channels > 8)
                return false;
            if (codec_->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC) {
                const int channels = codec_->ch_layout.nb_channels;
                av_channel_layout_uninit(&codec_->ch_layout);
                av_channel_layout_default(&codec_->ch_layout, channels);
            }
            AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
            // SDL can queue ordinary packed stereo PCM directly.
            const bool pcm16 = codec_->codec_id == AV_CODEC_ID_PCM_S16LE && codec_->sample_fmt == AV_SAMPLE_FMT_S16;
            const bool pcm32 = codec_->codec_id == AV_CODEC_ID_PCM_F32LE && codec_->sample_fmt == AV_SAMPLE_FMT_FLT;
            if ((pcm16 || pcm32) && av_channel_layout_compare(&codec_->ch_layout, &stereo) == 0) {
                output_format_ = pcm16 ? SDL_AUDIO_S16 : SDL_AUDIO_F32;
            } else {
                if (swr_alloc_set_opts2(&resample_, &stereo, AV_SAMPLE_FMT_FLT, codec_->sample_rate,
                                        &codec_->ch_layout, codec_->sample_fmt, codec_->sample_rate,
                                        0, nullptr) < 0 || swr_init(resample_) < 0) return false;
            }
            packet_ = av_packet_alloc();
            frame_ = av_frame_alloc();
            return packet_ && frame_;
        }

        int Rate() const { return codec_->sample_rate; }
        SDL_AudioFormat OutputFormat() const { return output_format_; }

        template<class Submit>
        bool Transfer(const Client& client, const Submit& submit) {
            bool produced = false;
            while (client.Current()) {
                const int result = av_read_frame(format_, packet_);
                if (result == AVERROR_EOF) {
                    if (avcodec_send_packet(codec_, nullptr) < 0 ||
                        !Receive(submit, produced)) return false;
                    return produced;
                }
                if (result < 0) return false;
                const bool ours = packet_->stream_index == audio_stream_;
                const int sent = ours ? avcodec_send_packet(codec_, packet_) : 0;
                av_packet_unref(packet_);
                if (sent < 0 || (ours && !Receive(submit, produced))) return false;
            }
            return false;
        }

        bool Rewind() {
            const auto first = format_->streams[audio_stream_]->start_time;
            if (av_seek_frame(format_, audio_stream_, first == AV_NOPTS_VALUE ? 0 : first,
                              AVSEEK_FLAG_BACKWARD) < 0) return false;
            avcodec_flush_buffers(codec_);
            if (!resample_) return true;
            swr_close(resample_);
            return swr_init(resample_) >= 0;
        }

    private:
        bool HasVisualStream() const {
            for (unsigned i = 0; i < format_->nb_streams; ++i) {
                const auto* stream = format_->streams[i];
                if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO ||
                    (stream->disposition & (AV_DISPOSITION_ATTACHED_PIC | AV_DISPOSITION_TIMED_THUMBNAILS)))
                    return true;
            }
            return false;
        }

        template<class Submit>
        bool Receive(const Submit& submit, bool& produced) {
            while (true) {
                const int result = avcodec_receive_frame(codec_, frame_);
                if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) return true;
                if (result < 0) return false;
                if (!resample_) {
                    const int frames = frame_->nb_samples;
                    const bool valid = frames >= 0 && frames <= Rate() * 2 && frame_->format == codec_->sample_fmt &&
                        frame_->ch_layout.nb_channels == 2 && frame_->sample_rate == Rate() && frame_->data[0];
                    const bool submitted = valid && (frames == 0 || submit(frame_->data[0],
                        frames * 2 * SDL_AUDIO_BYTESIZE(output_format_)));
                    av_frame_unref(frame_);
                    if (!submitted) return false;
                    produced = produced || frames > 0;
                    continue;
                }
                const int capacity = swr_get_out_samples(resample_, frame_->nb_samples);
                if (capacity < 0 || capacity > Rate() * 2) return false;
                samples_.resize(static_cast<size_t>(capacity) * 2);
                auto* output = reinterpret_cast<uint8_t*>(samples_.data());
                const int converted = swr_convert(resample_, &output, capacity,
                    const_cast<const uint8_t**>(frame_->extended_data), frame_->nb_samples);
                av_frame_unref(frame_);
                if (converted < 0) return false;
                if (converted != 0 && !submit(samples_.data(), converted * 2 * sizeof(float)))
                    return false;
                produced = produced || converted > 0;
            }
        }

        Mp4Input mp4_input_;
        AVFormatContext* format_{};
        AVCodecContext* codec_{};
        SwrContext* resample_{};
        AVPacket* packet_{};
        AVFrame* frame_{};
        int audio_stream_{-1};
        SDL_AudioFormat output_format_{SDL_AUDIO_F32};
        std::vector<float> samples_;
    };

    class VorbisDecoder {
    public:
        bool Open(const std::filesystem::path& path, const Client& client) {
            std::error_code error;
            if (!client.Current() || !std::filesystem::is_regular_file(path, error) ||
                std::filesystem::file_size(path, error) > std::numeric_limits<int32_t>::max()) return false;

            FILE* file = nullptr;
#ifdef _WIN32
            if (_wfopen_s(&file, path.c_str(), L"rb") != 0) return false;
#else
            file = std::fopen(path.c_str(), "rb");
            if (!file) return false;
#endif
            // The Vorbis decoder owns the file after opening, even on error.
            decoder_.reset(stb_vorbis_open_file(file, 1, nullptr, nullptr));
            if (!decoder_ || !client.Current()) return false;
            const auto info = stb_vorbis_get_info(decoder_.get());
            rate_ = info.sample_rate;
            return rate_ >= 8000 && rate_ <= 192000 && info.channels >= 1 && info.channels <= 6;
        }

        int Rate() const { return rate_; }
        SDL_AudioFormat OutputFormat() const { return SDL_AUDIO_S16; }

        template<class Submit>
        bool Transfer(const Client& client, const Submit& submit) {
            bool produced = false;
            while (client.Current()) {
                const int frames = stb_vorbis_get_samples_short_interleaved(decoder_.get(), 2,
                    samples_.data(), int(samples_.size()));
                if (frames <= 0) return produced && stb_vorbis_get_error(decoder_.get()) == VORBIS__no_error;
                if (!submit(samples_.data(), frames * 2 * sizeof(short))) return false;
                produced = true;
            }
            return false;
        }

        bool Rewind() { return stb_vorbis_seek_start(decoder_.get()) != 0; }

    private:
        std::unique_ptr<stb_vorbis, decltype(&stb_vorbis_close)> decoder_{nullptr, stb_vorbis_close};
        std::array<short,4096> samples_{};
        int rate_{};
    };

    template<class Decoder>
    void Stream(const std::filesystem::path& path, Client& client) {
        Decoder decoder;
        if (!decoder.Open(path, client) || !client.Current()) return;
        client.stage = "open audio device";
        const SDL_AudioSpec spec{decoder.OutputFormat(), 2, decoder.Rate()};
        std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)> stream(
            SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr),
            SDL_DestroyAudioStream);
        if (!stream) {
            if (trace_bgm) std::fprintf(stderr, "JSTARS_BGM_TRACE SDL=%s\n", SDL_GetError());
            return;
        }

        // Batch small decoder packets and refill before the queue runs low.
        // Playback, gain changes and cancellation share the worker's wake signal.
        const int frame_bytes = spec.channels * SDL_AUDIO_BYTESIZE(spec.format);
        const int bytes_per_second = spec.freq * frame_bytes;
        const int queue_limit = bytes_per_second * 16 / 100;
        const int refill_mark = bytes_per_second / 10;
        const int batch_size = spec.freq / 30 * frame_bytes;
        std::vector<uint8_t> pending;
        pending.reserve(batch_size);
        bool playing = false;
        float applied_gain = -1.f;
        const auto flush = [&] {
            while (client.Current()) {
                const float gain = volume_.load(std::memory_order_relaxed);
                if (gain != applied_gain) {
                    if (!SDL_SetAudioStreamGain(stream.get(), gain)) return false;
                    applied_gain = gain;
                }
                const int queued = SDL_GetAudioStreamQueued(stream.get());
                if (queued < 0) return false;
                if (queued < queue_limit) {
                    if (!SDL_PutAudioStreamData(stream.get(), pending.data(), static_cast<int>(pending.size())))
                        return false;
                    if (!playing) {
                        if (!SDL_ResumeAudioStreamDevice(stream.get())) return false;
                        ready_revision_.store(client.revision, std::memory_order_release);
                        if (trace_bgm) std::fprintf(stderr, "JSTARS_BGM_TRACE device_ready hz=%d\n", spec.freq);
                        playing = true;
                    }
                    return true;
                }
                const auto delay = std::chrono::milliseconds((queued - refill_mark) * int64_t{1000} / bytes_per_second);
                std::unique_lock lock(mutex_);
                wake_.wait_for(lock, delay, [&] {
                    return !client.Current() || volume_.load(std::memory_order_relaxed) != applied_gain;
                });
            }
            return false;
        };
        const auto submit = [&](const void* data, int bytes) {
            auto* first = static_cast<const uint8_t*>(data);
            while (bytes > 0 && client.Current()) {
                const int count = std::min(bytes, batch_size - static_cast<int>(pending.size()));
                pending.insert(pending.end(), first, first + count);
                first += count;
                bytes -= count;
                if (pending.size() == static_cast<size_t>(batch_size)) {
                    if (!flush()) return false;
                    pending.clear();
                }
            }
            return client.Current();
        };
        client.stage = "decode or queue audio";
        while (client.Current() && decoder.Transfer(client, submit) && client.Current()) {
            if (!pending.empty() && !flush()) break;
            pending.clear();
            if (!decoder.Rewind()) {
                client.stage = "loop seek";
                break;
            }
        }
    }

    bool Matches(const std::atomic<uint64_t>& state) const {
        const auto value = state.load(std::memory_order_acquire);
        return value != 0 && value == revision_.load(std::memory_order_acquire);
    }

    void Run() {
        uint64_t handled = 0;
        while (true) {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [&] { return shutdown_ || handled != revision_.load(); });
            if (shutdown_) return;
            handled = revision_.load();
            Client client{*this, handled};
            try {
                auto path = path_;
                lock.unlock();
                if (path.empty()) continue;
                if (GetFormat(path) == Format::Ogg) Stream<VorbisDecoder>(path, client);
                else Stream<Decoder>(path, client);
            } catch (const std::exception&) {
                // A missing or unplayable file leaves the native BGM available.
            }
            if (client.Current()) {
                ready_revision_.store(0, std::memory_order_release);
                failed_revision_.store(handled, std::memory_order_release);
                std::fprintf(stderr, "JSTARS_CUSTOM_BGM playback unavailable stage=%s\n", client.stage);
            }
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    std::filesystem::path path_;
    std::atomic<uint64_t> revision_{0};
    std::atomic<uint64_t> ready_revision_{0};
    std::atomic<uint64_t> failed_revision_{0};
    std::atomic<float> volume_{1.f};
    std::thread worker_;
    bool shutdown_{};
};

}  // namespace JStarsCustomBgm
