#include "Renderer.hpp"
#include <Geode/binding/PlayLayer.hpp>

#include "Bot.hpp"

using namespace geode::prelude;

namespace render {
    asp::fs::Path folder() { return Bot::root() / "renders"; }
}

#ifndef GEODE_IS_ANDROID

namespace render {
    bool active() { return false; }
    Result<std::string> start(std::string const&, int, int, int, bool) { return Err("Render is Android only"); }
    void frame(PlayLayer*, float) {}
    void tick() {}
    void onReset() {}
    bool fixedStep() { return false; }
    bool holdGame() { return false; }
    void levelDone() {}
    void stop() {}
    int fps() { return 60; }
}

#else

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}
#include <Geode/binding/EndLevelLayer.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <algorithm>
#include <cstring>
#include "Bot.hpp"
#include "Tools.hpp"
#include "IntroCard.hpp"
#include <atomic>
#include <chrono>
#include <fstream>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

namespace {
    constexpr GLenum kDepthStencil = 0x88F0; // GL_DEPTH24_STENCIL8_OES

    // taps the FMOD master bus, so music, SFX and song triggers are all captured
    std::mutex g_pcmLock;
    std::vector<int16_t> g_pcm; // interleaved stereo
    std::atomic<bool> g_recording = false;
    FMOD::DSP* g_dsp = nullptr;

    FMOD_RESULT F_CALL tap(FMOD_DSP_STATE*, float* in, float* out, unsigned int length, int inCh, int* outCh) {
        std::memcpy(out, in, sizeof(float) * length * inCh);
        *outCh = inCh;
        if (g_recording && inCh > 0) {
            std::lock_guard l(g_pcmLock);
            if (g_pcm.size() < 48000u * 2 * 60 * 20) // 20 minutes max
                for (unsigned i = 0; i < length; ++i)
                    for (int c = 0; c < 2; ++c)
                        g_pcm.push_back(static_cast<int16_t>(std::clamp(in[i * inCh + std::min(c, inCh - 1)], -1.f, 1.f) * 32767.f));
        }
        return FMOD_OK;
    }

    FMOD::ChannelGroup* master() {
        FMOD::ChannelGroup* group = nullptr;
        if (auto e = FMODAudioEngine::get(); e && e->m_system) e->m_system->getMasterChannelGroup(&group);
        return group;
    }

    void detachTap() {
        g_recording = false;
        if (!g_dsp) return;
        if (auto group = master()) group->removeDSP(g_dsp);
        g_dsp->release();
        g_dsp = nullptr;
    }

    bool attachTap() {
        detachTap();
        auto group = master();
        if (!group) return false;
        FMOD_DSP_DESCRIPTION desc = {};
        desc.pluginsdkversion = FMOD_PLUGIN_SDK_VERSION;
        std::strncpy(desc.name, "cbfbot_tap", sizeof(desc.name) - 1);
        desc.numinputbuffers = 1;
        desc.numoutputbuffers = 1;
        desc.read = tap;
        if (FMODAudioEngine::get()->m_system->createDSP(&desc, &g_dsp) != FMOD_OK) return false;
        return group->addDSP(FMOD_CHANNELCONTROL_DSP_HEAD, g_dsp) == FMOD_OK;
    }

    struct Session {
        AVFormatContext* fmt = nullptr;
        AVCodecContext* ctx = nullptr;
        AVStream* stream = nullptr;
        AVFrame* yuv = nullptr;
        AVPacket* pkt = nullptr;
        SwsContext* sws = nullptr;

        std::thread worker;
        std::mutex lock;
        std::condition_variable cv;
        std::deque<std::vector<uint8_t>> queue;
        bool closing = false;
        std::atomic<bool> failed = false;

        AVCodecContext* actx = nullptr;
        AVStream* astream = nullptr;
        AVFrame* aframe = nullptr;
        size_t audioPos = 0;       // in sample pairs
        bool audioPass = false;    // second pass: real-time, sound only
        bool wantAudio = false;
        int introLeft = -1;   // card frames still to draw, -1 = not decided
        int introFrames = 0;  // card frames at the start of the video (silent)
        Ref<CCNode> card;
        float tailTime = -1.f;
        float oldSpeed = 1.f;
        std::string path;

        int width = 0, height = 0, fps = 60, tail = -1;
        int64_t pts = 0;
        GLuint fbo = 0, tex = 0, depth = 0;

        // nullptr flushes the encoder
        bool encode(AVCodecContext* c, AVStream* st, AVFrame* f) {
            if (avcodec_send_frame(c, f) < 0) return false;
            while (true) {
                int r = avcodec_receive_packet(c, pkt);
                if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return true;
                if (r < 0) return false;
                av_packet_rescale_ts(pkt, c->time_base, st->time_base);
                pkt->stream_index = st->index;
                if (av_write_frame(fmt, pkt) < 0) return false;
            }
        }

        // encode sound up to the current video time, padding with silence
        bool encodeAudio() {
            if (!actx) return true;
            size_t until = static_cast<size_t>(pts) * actx->sample_rate / fps;
            size_t offset = static_cast<size_t>(introFrames) * actx->sample_rate / fps;
            std::lock_guard l(g_pcmLock);
            while (audioPos + actx->frame_size <= until) {
                if (av_frame_make_writable(aframe) < 0) return false;
                for (int c = 0; c < 2; ++c) {
                    auto dst = reinterpret_cast<float*>(aframe->data[c]);
                    for (int i = 0; i < actx->frame_size; ++i) {
                        size_t at = audioPos + i; // silence under the intro card
                        size_t idx = at < offset ? g_pcm.size() : (at - offset) * 2 + c;
                        dst[i] = idx < g_pcm.size() ? g_pcm[idx] / 32768.f : 0.f;
                    }
                }
                aframe->pts = audioPos;
                audioPos += actx->frame_size;
                if (!encode(actx, astream, aframe)) return false;
            }
            return true;
        }

        void run() {
            while (true) {
                std::vector<uint8_t> rgba;
                {
                    std::unique_lock l(lock);
                    cv.wait(l, [this] { return closing || !queue.empty(); });
                    if (queue.empty()) break;
                    rgba = std::move(queue.front());
                    queue.pop_front();
                }
                cv.notify_all();
                if (failed) continue;
                // GL rows are bottom-up: feed swscale a negative stride
                uint8_t const* src[1] = { rgba.data() + static_cast<size_t>(height - 1) * width * 4 };
                int stride[1] = { -width * 4 };
                if (av_frame_make_writable(yuv) < 0) { failed = true; continue; }
                sws_scale(sws, src, stride, 0, height, yuv->data, yuv->linesize);
                yuv->pts = pts;
                { std::lock_guard l(lock); ++pts; }
                if (!encode(ctx, stream, yuv)) failed = true;
            }
        }

        void freeAll() {
            if (sws) sws_freeContext(sws);
            av_frame_free(&yuv);
            av_packet_free(&pkt);
            avcodec_free_context(&ctx);
            av_frame_free(&aframe);
            avcodec_free_context(&actx);
            if (fmt) {
                if (fmt->pb) avio_closep(&fmt->pb);
                avformat_free_context(fmt);
            }
            if (fbo) glDeleteFramebuffers(1, &fbo);
            if (depth) glDeleteRenderbuffers(1, &depth);
            if (tex) glDeleteTextures(1, &tex);
        }
    };

    Session* g_s = nullptr;

    // on-screen render log, also written next to the video
    std::vector<std::string> g_log;
    Ref<CCLabelBMFont> g_overlay;
    std::chrono::steady_clock::time_point g_started;

    double elapsed() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - g_started).count();
    }

    void note(std::string const& line) {
        log::info("render: {}", line);
        g_log.push_back(fmt::format("[{:.1f}s] {}", elapsed(), line));
    }

    void dropOverlay() {
        if (g_overlay) g_overlay->removeFromParent();
        g_overlay = nullptr;
    }

    void showOverlay(std::string const& status) {
        auto scene = CCScene::get();
        if (!scene) return;
        if (!g_overlay || g_overlay->getParent() != scene) {
            dropOverlay();
            g_overlay = CCLabelBMFont::create("", "chatFont.fnt");
            g_overlay->setAnchorPoint({ 0.f, 1.f });
            g_overlay->setScale(0.6f);
            g_overlay->setPosition({ 4.f, CCDirector::get()->getWinSize().height - 4.f });
            scene->addChild(g_overlay, 1000);
        }
        std::string text = status;
        for (size_t i = g_log.size() > 6 ? g_log.size() - 6 : 0; i < g_log.size(); ++i)
            text += "\n" + g_log[i];
        g_overlay->setString(text.c_str());
    }

    bool openCodec(Session& s, char const* name, AVPixelFormat pix, int mbps) {
        auto codec = avcodec_find_encoder_by_name(name);
        if (!codec) return false;
        s.ctx = avcodec_alloc_context3(codec);
        s.ctx->width = s.width;
        s.ctx->height = s.height;
        s.ctx->pix_fmt = pix;
        s.ctx->time_base = { 1, s.fps };
        s.ctx->framerate = { s.fps, 1 };
        s.ctx->bit_rate = static_cast<int64_t>(mbps) * 1000000;
        s.ctx->gop_size = s.fps;
        // no GLOBAL_HEADER for mediacodec: FFmpeg then encodes a dummy frame and flushes, and some phones
        // don't restart with a keyframe (first 2 s unplayable). mp4 takes SPS/PPS from the first packet.
        if (std::string_view(name) == "mpeg4" && (s.fmt->oformat->flags & AVFMT_GLOBALHEADER))
            s.ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        AVDictionary* opts = nullptr;
        av_dict_set(&opts, "ndk_codec", "1", 0);
        int r = avcodec_open2(s.ctx, codec, &opts);
        av_dict_free(&opts);
        if (r < 0) avcodec_free_context(&s.ctx);
        return r >= 0;
    }
}

namespace render {
    bool active() { return g_s != nullptr; }
    int fps() { return g_s ? g_s->fps : 60; }

    Result<std::string> start(std::string const& name, int height, int fps, int mbps, bool audio) {
        if (g_s) return Err("Already rendering");

        std::error_code ec;
        auto dirStr = folder().string();
        std::filesystem::create_directories(dirStr, ec);
        std::string path = dirStr + "/" + name + ".mp4";
        for (int i = 2; std::filesystem::exists(path, ec); ++i)
            path = fmt::format("{}/{}_{}.mp4", dirStr, name, i);

        auto s = std::make_unique<Session>();
        auto fail = [&](char const* why) { s->freeAll(); return Err(std::string(why)); };

        auto win = CCDirector::get()->getWinSize();
        s->height = height;
        s->width = (static_cast<int>(height * win.width / win.height) + 8) / 16 * 16;
        s->fps = fps;

        if (avformat_alloc_output_context2(&s->fmt, nullptr, "mp4", path.c_str()) < 0) return fail("Muxer failed");

        AVPixelFormat pix = AV_PIX_FMT_NV12;
        std::string codec = "h264_mediacodec";
        if (!openCodec(*s, codec.c_str(), pix, mbps)) {
            pix = AV_PIX_FMT_YUV420P;
            codec = "mpeg4";
            if (!openCodec(*s, codec.c_str(), pix, mbps)) return fail("No usable encoder");
        }

        s->stream = avformat_new_stream(s->fmt, nullptr);
        s->stream->time_base = s->ctx->time_base;
        avcodec_parameters_from_context(s->stream->codecpar, s->ctx);
        if (audio) {
            auto aac = avcodec_find_encoder_by_name("aac");
            int rate = 0;
            FMODAudioEngine::get()->m_system->getSoftwareFormat(&rate, nullptr, nullptr);
            if (!aac || rate <= 0) return fail("No audio encoder");
            s->actx = avcodec_alloc_context3(aac);
            s->actx->sample_rate = rate;
            s->actx->sample_fmt = AV_SAMPLE_FMT_FLTP;
            av_channel_layout_default(&s->actx->ch_layout, 2);
            s->actx->bit_rate = 192000;
            s->actx->time_base = { 1, rate };
            if (s->fmt->oformat->flags & AVFMT_GLOBALHEADER) s->actx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
            if (avcodec_open2(s->actx, aac, nullptr) < 0) return fail("AAC failed to open");
            s->astream = avformat_new_stream(s->fmt, nullptr);
            s->astream->time_base = s->actx->time_base;
            avcodec_parameters_from_context(s->astream->codecpar, s->actx);
            s->aframe = av_frame_alloc();
            s->aframe->format = AV_SAMPLE_FMT_FLTP;
            s->aframe->nb_samples = s->actx->frame_size;
            av_channel_layout_copy(&s->aframe->ch_layout, &s->actx->ch_layout);
            if (av_frame_get_buffer(s->aframe, 0) < 0) return fail("Out of memory");
        }

        if (avio_open(&s->fmt->pb, path.c_str(), AVIO_FLAG_WRITE) < 0) return fail("Cannot write file");
        if (avformat_write_header(s->fmt, nullptr) < 0) return fail("Header failed");

        s->yuv = av_frame_alloc();
        s->yuv->format = pix;
        s->yuv->width = s->width;
        s->yuv->height = s->height;
        if (av_frame_get_buffer(s->yuv, 0) < 0) return fail("Out of memory");
        s->pkt = av_packet_alloc();
        s->sws = sws_getContext(s->width, s->height, AV_PIX_FMT_RGBA, s->width, s->height, pix,
            SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
        if (!s->sws) return fail("Scaler failed");

        GLint oldFbo = 0, oldTex = 0, oldRb = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &oldFbo);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTex);
        glGetIntegerv(GL_RENDERBUFFER_BINDING, &oldRb);
        glGenTextures(1, &s->tex);
        glBindTexture(GL_TEXTURE_2D, s->tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, s->width, s->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenRenderbuffers(1, &s->depth);
        glBindRenderbuffer(GL_RENDERBUFFER, s->depth);
        glRenderbufferStorage(GL_RENDERBUFFER, kDepthStencil, s->width, s->height);
        glGenFramebuffers(1, &s->fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, s->fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s->tex, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, s->depth);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, s->depth);
        bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, oldFbo);
        glBindRenderbuffer(GL_RENDERBUFFER, oldRb);
        ccGLBindTexture2D(oldTex); // keep cocos' texture cache in sync
        glBindTexture(GL_TEXTURE_2D, oldTex);
        if (!ok) return fail("Framebuffer unsupported");

        {
            std::lock_guard l(g_pcmLock);
            g_pcm.clear();
        }
        s->path = path;
        s->wantAudio = audio;
        s->oldSpeed = tools::speed;
        tools::speed = 1.f;
        tools::applyAudio();
        if (auto group = master()) group->setMute(true); // video pass is silent

        g_log.clear();
        g_started = std::chrono::steady_clock::now();
        note(fmt::format("{} {}x{} @{}fps {}Mbps", codec, s->width, s->height, fps, mbps));
        note(path);
        g_s = s.release();
        g_s->worker = std::thread([p = g_s] { p->run(); });
        return Ok(codec);
    }

    bool fixedStep() { return g_s && !g_s->audioPass; }
    bool holdGame() { return g_s && !g_s->audioPass && g_s->introLeft != 0; }

    void tick() { // first physics step is time zero for both passes
        if (g_s && g_s->audioPass) g_recording = true;
    }

    void onReset() {
        if (!g_s || !g_s->audioPass) return;
        g_recording = false;
        std::lock_guard l(g_pcmLock);
        g_pcm.clear();
    }

    static void startAudioPass(PlayLayer* pl) {
        auto& s = *g_s;
        { // wait for the encoder so s.pts is final
            std::lock_guard l(s.lock);
            s.closing = true;
        }
        s.cv.notify_all();
        s.worker.join();

        if (auto group = master()) group->setMute(false);
        note(fmt::format("video done: {} frames", s.pts));
        if (!attachTap()) {
            note("audio capture failed");
            return stop();
        }
        note("recording audio");
        s.audioPass = true;
        // generous limit: video length plus 10 s
        s.tailTime = static_cast<float>(s.pts) / s.fps + 10.f;
        Notification::create("Video done, recording audio", NotificationIcon::Info)->show();

        EndLevelLayer* end = CCScene::get()->getChildByType<EndLevelLayer>(0);
        if (!end) end = pl->getChildByType<EndLevelLayer>(0);
        if (end) end->onReplay(nullptr);
        else pl->resetLevelFromStart();
    }

    void frame(PlayLayer* pl, float dt) {
        if (!g_s || !pl) return;
        auto& s = *g_s;

        if (s.audioPass) {
            if (pl->m_isPaused) g_recording = false;
            else if (Bot::get().step >= 0) g_recording = true;
            // done once the sound is as long as the video
            size_t need = static_cast<size_t>(s.pts - s.introFrames) * s.actx->sample_rate / s.fps;
            size_t have;
            {
                std::lock_guard l(g_pcmLock);
                have = g_pcm.size() / 2;
            }
            showOverlay(fmt::format("AUDIO {:.1f} / {:.1f} s", static_cast<double>(have) / s.actx->sample_rate,
                static_cast<double>(s.pts - s.introFrames) / s.fps));
            if (s.tailTime > 0.f) s.tailTime -= dt; // safety net if the capture stalls
            if (have >= need || (s.tailTime <= 0.f && s.tailTime > -1.f)) stop();
            return;
        }
        if (pl->m_isPaused) return;
        if (s.introLeft < 0) {
            s.introLeft = 0;
            if (intro::wanted()) {
                s.card = intro::make();
                s.introLeft = s.introFrames = s.fps * 4;
                note("intro card");
            }
        }
        CCNode* target = pl;
        if (s.introLeft > 0) {
            --s.introLeft;
            target = s.card;
        }
        else if (Bot::get().step < 0) return;

        GLint oldFbo = 0, view[4] = {};
        GLfloat clear[4] = {};
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &oldFbo);
        glGetIntegerv(GL_VIEWPORT, view);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);

        std::vector<uint8_t> rgba(static_cast<size_t>(s.width) * s.height * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, s.fbo);
        glViewport(0, 0, s.width, s.height);
        glClearColor(0.f, 0.f, 0.f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        target->visit();
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, s.width, s.height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());

        glBindFramebuffer(GL_FRAMEBUFFER, oldFbo);
        glViewport(view[0], view[1], view[2], view[3]);
        glClearColor(clear[0], clear[1], clear[2], clear[3]);

        {
            std::unique_lock l(s.lock);
            s.cv.wait(l, [&] { return s.queue.size() < 4; }); // cap memory use
            s.queue.push_back(std::move(rgba));
        }
        s.cv.notify_all();

        {
            std::lock_guard l(s.lock);
            double done = static_cast<double>(s.pts);
            double real = std::max(elapsed(), 0.001);
            showOverlay(fmt::format("VIDEO frame {}  {:.1f}s  |  {:.1f} fps  speed {:.2f}x",
                static_cast<int64_t>(done), done / s.fps, done / real, done / s.fps / real));
        }
        if (s.failed) {
            note("encoder error");
            return stop();
        }
        if (s.tail > 0 && --s.tail == 0) {
            if (!s.wantAudio) return stop();
            startAudioPass(pl);
        }
    }

    void levelDone() {
        if (!g_s) return;
        if (!g_s->audioPass) g_s->tail = g_s->fps * 4;
    }

    void stop() {
        if (!g_s) return;
        auto s = g_s;
        g_s = nullptr;
        {
            std::lock_guard l(s->lock);
            s->closing = true;
        }
        s->cv.notify_all();
        if (s->worker.joinable()) s->worker.join();
        detachTap();
        // merge: video packets are already in the file, add the audio and close it
        bool ok = !s->failed && s->encode(s->ctx, s->stream, nullptr) && s->encodeAudio()
            && (!s->actx || s->encode(s->actx, s->astream, nullptr)) && av_write_trailer(s->fmt) == 0;
        bool empty = s->pts == 0;
        // leave playback so the player's own taps work again
        auto& bot = Bot::get();
        bot.mode = Mode::Idle;
        bot.noMacro = false;
        bot.liveValid = false;
        Bot::restoreStepFlags();
        note(fmt::format("{}: {} frames in {:.1f}s", ok ? "saved" : "failed", s->pts, elapsed()));
        if (!empty) {
            std::ofstream out(s->path + ".log");
            for (auto const& line : g_log) out << line << '\n';
        }
        dropOverlay();
        auto path = s->path;
        tools::speed = s->oldSpeed;
        if (auto group = master()) group->setMute(false);
        tools::applyAudio();
        s->freeAll();
        delete s;
        {
            std::lock_guard l(g_pcmLock);
            g_pcm = {};
        }
        std::error_code ec;
        if (empty) std::filesystem::remove(path, ec);
        Notification::create(ok && !empty ? "Render saved" : empty ? "Render cancelled" : "Render failed",
            ok && !empty ? NotificationIcon::Success : NotificationIcon::Error)->show();
    }
}

#endif
