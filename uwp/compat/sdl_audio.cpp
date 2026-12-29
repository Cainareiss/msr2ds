// SPDX-License-Identifier: GPL-3.0-or-later
// Actual PCM playback; source samples are resampled by XAudio2 to the device.
#include "SDL3/SDL.h"
#include <windows.h>
#include <xaudio2.h>
#include <array>
#include <atomic>
#include <cstring>
#include <new>
extern "C" void msr_sdl_error(const char *);
struct SDL_AudioStream final : IXAudio2VoiceCallback {
    struct Block { std::array<BYTE, 4096> bytes; std::atomic<bool> busy{false}; };
    IXAudio2 *engine{};
    IXAudio2MasteringVoice *master{};
    IXAudio2SourceVoice *source{};
    std::array<Block, 4> blocks;
    SDL_AudioSpec spec{};
    SDL_AudioStreamCallback callback{};
    void *user{};
    std::atomic<bool> running{false};
    bool paused{true};
    void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) noexcept override {}
    void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() noexcept override {}
    void STDMETHODCALLTYPE OnStreamEnd() noexcept override {}
    void STDMETHODCALLTYPE OnBufferStart(void *) noexcept override {}
    void STDMETHODCALLTYPE OnLoopEnd(void *) noexcept override {}
    void STDMETHODCALLTYPE OnVoiceError(void *, HRESULT) noexcept override { running.store(false); }
    void STDMETHODCALLTYPE OnBufferEnd(void *context) noexcept override {
        static_cast<Block *>(context)->busy.store(false);
        try { if (running.load()) callback(user, this, 2048, 2048); }
        catch (...) { running.store(false); } // exceptions must never cross the XAudio2 callback ABI
    }
    ~SDL_AudioStream() {
        running.store(false);
        if (source) source->DestroyVoice(); // waits until source callbacks finish
        if (master) master->DestroyVoice();
        if (engine) engine->Release();
    }
};
namespace { std::atomic<SDL_AudioStream *> device{nullptr}; }
extern "C" {
SDL_AudioStream *SDL_OpenAudioDeviceStream(SDL_AudioDeviceID id, const SDL_AudioSpec *spec,
                                         SDL_AudioStreamCallback callback, void *user) {
    const char *driver = getenv("SDL_AUDIO_DRIVER");
    if (driver && *driver && std::strcmp(driver, "xaudio2")) {
        msr_sdl_error("The packaged runtime only supports the XAudio2 output driver"); return nullptr;
    }
    if (id != SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK || !spec || spec->format != SDL_AUDIO_S16 ||
        spec->channels != 2 || spec->freq <= 0 || !callback) {
        msr_sdl_error("UWP audio requires stereo PCM16 on the default playback device"); return nullptr;
    }
    auto *s = new(std::nothrow) SDL_AudioStream;
    if (!s) return nullptr;
    s->spec = *spec; s->callback = callback; s->user = user;
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM; format.nChannels = 2; format.nSamplesPerSec = spec->freq;
    format.wBitsPerSample = 16; format.nBlockAlign = 4; format.nAvgBytesPerSec = format.nSamplesPerSec * 4;
    if (FAILED(XAudio2Create(&s->engine, 0, XAUDIO2_DEFAULT_PROCESSOR)) ||
        FAILED(s->engine->CreateMasteringVoice(&s->master)) ||
        FAILED(s->engine->CreateSourceVoice(&s->source, &format, 0, XAUDIO2_DEFAULT_FREQ_RATIO, s))) {
        msr_sdl_error("XAudio2 could not open the default playback device"); delete s; return nullptr;
    }
    SDL_AudioStream *expected = nullptr;
    if (!device.compare_exchange_strong(expected, s)) { msr_sdl_error("A UWP audio stream is already open"); delete s; return nullptr; }
    return s;
}
bool SDL_ResumeAudioStreamDevice(SDL_AudioStream *s) {
    if (!s) return false;
    if (!s->paused) return true;
    s->running.store(true); s->callback(s->user, s, 4096, 4096);
    if (FAILED(s->source->Start())) { s->running.store(false); msr_sdl_error("XAudio2 source start failed"); return false; }
    s->paused = false; return true;
}
bool SDL_AudioStreamDevicePaused(SDL_AudioStream *s) { return !s || s->paused; }
bool SDL_PutAudioStreamData(SDL_AudioStream *s, const void *data, int length) {
    if (!s || !data || length <= 0 || length > 4096 || length % 4) return false;
    for (auto &block : s->blocks) {
        bool expected = false;
        if (!block.busy.compare_exchange_strong(expected, true)) continue;
        std::memcpy(block.bytes.data(), data, size_t(length));
        XAUDIO2_BUFFER buffer{}; buffer.AudioBytes = UINT32(length); buffer.pAudioData = block.bytes.data(); buffer.pContext = &block;
        if (SUCCEEDED(s->source->SubmitSourceBuffer(&buffer))) return true;
        block.busy.store(false); msr_sdl_error("XAudio2 source buffer submission failed"); return false;
    }
    msr_sdl_error("XAudio2 PCM queue is full"); return false;
}
void SDL_DestroyAudioStream(SDL_AudioStream *s) {
    if (!s) return;
    auto *expected = s;
    if (device.compare_exchange_strong(expected, nullptr)) delete s;
}
void msr_sdl_audio_shutdown(void) { delete device.exchange(nullptr); }
SDL_AudioDeviceID SDL_GetAudioStreamDevice(SDL_AudioStream *s) { return s ? 1 : 0; }
bool SDL_GetAudioDeviceFormat(SDL_AudioDeviceID id, SDL_AudioSpec *spec, int *frames) {
    auto *s = device.load(); if (id != 1 || !s) return false;
    XAUDIO2_VOICE_DETAILS details{}; s->master->GetVoiceDetails(&details);
    if (spec) *spec = {SDL_AUDIO_S16, int(details.InputChannels), int(details.InputSampleRate)};
    if (frames) *frames = 512; return true;
}
const char *SDL_GetAudioDeviceName(SDL_AudioDeviceID) { return "UWP default playback device"; }
const char *SDL_GetCurrentAudioDriver(void) { return "XAudio2"; }
}
