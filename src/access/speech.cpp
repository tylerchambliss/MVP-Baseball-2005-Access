#include "access/speech.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <sapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <mutex>
#include <thread>

#include <prism.h>

#include "app/app.h"
#include "core/log.h"

namespace access {

bool g_access_enabled = true;
bool g_speech_muted = false;
bool g_access_log = true;
bool g_pitch_cues = true;
bool g_batting_cues = true;
bool g_slow_pitch = true;
bool g_fielding_cues = true;
bool g_hints_mode = true;
bool g_auto_announce_events = true;
uint32_t g_cue_volume = 65;

namespace {

constexpr size_t kMaxHistory = 50;
constexpr int64_t kDedupWindowMs = 250;

// Dynamically resolved Prism C API function pointers (v0.18.4 ABI)
struct PrismApi {
    HMODULE dll = nullptr;
    decltype(&prism_config_init) config_init = nullptr;
    decltype(&prism_init) init = nullptr;
    decltype(&prism_shutdown) shutdown = nullptr;
    decltype(&prism_registry_count) registry_count = nullptr;
    decltype(&prism_registry_id_at) registry_id_at = nullptr;
    decltype(&prism_registry_name) registry_name = nullptr;
    decltype(&prism_registry_acquire_best) acquire_best = nullptr;
    decltype(&prism_backend_name) backend_name = nullptr;
    decltype(&prism_backend_initialize) backend_initialize = nullptr;
    decltype(&prism_backend_output) backend_output = nullptr;
    decltype(&prism_backend_speak) backend_speak = nullptr;
    decltype(&prism_backend_stop) backend_stop = nullptr;
    decltype(&prism_backend_free) backend_free = nullptr;
    decltype(&prism_error_string) error_string = nullptr;

    bool Load() {
        auto path = app::ExeDir() / L"prism.dll";
        dll = LoadLibraryW(path.c_str());
        if (!dll) dll = LoadLibraryW(L"prism.dll");
        if (!dll) return false;
#define RESOLVE(field, sym)                                                     \
    field = reinterpret_cast<decltype(field)>(GetProcAddress(dll, #sym));       \
    if (!field) return false
        RESOLVE(config_init, prism_config_init);
        RESOLVE(init, prism_init);
        RESOLVE(shutdown, prism_shutdown);
        RESOLVE(registry_count, prism_registry_count);
        RESOLVE(registry_id_at, prism_registry_id_at);
        RESOLVE(registry_name, prism_registry_name);
        RESOLVE(acquire_best, prism_registry_acquire_best);
        RESOLVE(backend_name, prism_backend_name);
        RESOLVE(backend_initialize, prism_backend_initialize);
        RESOLVE(backend_output, prism_backend_output);
        RESOLVE(backend_speak, prism_backend_speak);
        RESOLVE(backend_stop, prism_backend_stop);
        RESOLVE(backend_free, prism_backend_free);
        RESOLVE(error_string, prism_error_string);
#undef RESOLVE
        return true;
    }

    void Unload() {
        if (dll) {
            FreeLibrary(dll);
            dll = nullptr;
        }
    }
};

struct SpeechJob {
    enum class Kind { Speak, Stop };
    Kind kind = Kind::Speak;
    std::string text;
    bool interrupt = true;
};

std::mutex g_mutex;
std::condition_variable g_cv;
std::deque<SpeechJob> g_queue;
std::thread g_worker;
std::atomic<bool> g_running{false};
std::atomic<bool> g_initialized{false};

std::deque<std::string> g_history;
int g_history_pos = -1;  // -1 = live end; 0 = most recent

std::deque<std::string> g_notifications;
int g_notify_pos = -1;

std::string g_last_spoken;
std::string g_last_dedup_text;
std::chrono::steady_clock::time_point g_last_dedup_time{};

std::mutex g_log_mutex;
FILE* g_log_file = nullptr;

std::string g_backend_name = "Uninitialized";
std::mutex g_backend_mutex;

void SetBackendName(const std::string& name) {
    std::lock_guard lock(g_backend_mutex);
    g_backend_name = name;
}

void OpenTranscriptLog() {
    if (!g_access_log) return;
    std::lock_guard lock(g_log_mutex);
    if (g_log_file) return;
    auto log_path = app::ExeDir() / L"mvp05-access-speech.log";
    g_log_file = _wfopen(log_path.c_str(), L"ab");
    if (g_log_file) {
        std::fprintf(g_log_file, "\n=== MVP Baseball 2005 Access speech log started ===\n");
        std::fflush(g_log_file);
    }
}

void CloseTranscriptLog() {
    std::lock_guard lock(g_log_mutex);
    if (g_log_file) {
        std::fprintf(g_log_file, "=== MVP Baseball 2005 Access speech log stopped ===\n");
        std::fclose(g_log_file);
        g_log_file = nullptr;
    }
}

void WriteTranscript(const char* category, const std::string& text) {
    if (!g_access_log) return;
    std::lock_guard lock(g_log_mutex);
    if (!g_log_file) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::fprintf(g_log_file, "[%02u:%02u:%02u.%03u] [%s] %s\n",
                 st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                 category ? category : "speech", text.c_str());
    std::fflush(g_log_file);
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    if (n <= 0) {
        n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), int(s.size()), nullptr, 0);
        if (n <= 0) return {};
        std::wstring out(size_t(n), L'\0');
        MultiByteToWideChar(CP_ACP, 0, s.c_str(), int(s.size()), out.data(), n);
        return out;
    }
    std::wstring out(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), out.data(), n);
    return out;
}

void WorkerLoop() {
    HRESULT hr_com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    PrismApi prism;
    PrismContext* prism_ctx = nullptr;
    PrismBackend* prism_backend = nullptr;
    ISpVoice* sapi_voice = nullptr;
    bool using_prism = false;

    if (prism.Load()) {
        PrismConfig cfg = prism.config_init();
        prism_ctx = prism.init(&cfg);
        if (prism_ctx) {
            size_t count = prism.registry_count(prism_ctx);
            LOGR("access: Prism initialized (%zu registered backends)", count);
            for (size_t i = 0; i < count; i++) {
                PrismBackendId id = prism.registry_id_at(prism_ctx, i);
                const char* nm = prism.registry_name(prism_ctx, id);
                LOGI("access:   Prism backend[%zu]: %s", i, nm ? nm : "(null)");
            }
            prism_backend = prism.acquire_best(prism_ctx);
            if (prism_backend) {
                PrismError err = prism.backend_initialize(prism_backend);
                const char* nm = prism.backend_name(prism_backend);
                if (err == PRISM_OK || err == PRISM_ERROR_ALREADY_INITIALIZED) {
                    using_prism = true;
                    SetBackendName(nm ? nm : "Prism");
                    LOGR("access: using Prism backend: %s", nm ? nm : "Prism");
                } else {
                    LOGW("access: Prism backend %s failed init: %s",
                         nm ? nm : "(unknown)", prism.error_string(err));
                    prism.backend_free(prism_backend);
                    prism_backend = nullptr;
                }
            } else {
                LOGW("access: Prism found no active backend, trying SAPI5 fallback");
            }
        } else {
            LOGW("access: prism_init returned null, trying SAPI5 fallback");
        }
    } else {
        LOGW("access: prism.dll not loaded, trying SAPI5 fallback");
    }

    if (!using_prism) {
        HRESULT hr = CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice,
                                      reinterpret_cast<void**>(&sapi_voice));
        if (SUCCEEDED(hr) && sapi_voice) {
            SetBackendName("SAPI5");
            LOGR("access: using SAPI5 fallback voice");
        } else {
            SetBackendName("LogOnly");
            LOGW("access: SAPI5 fallback unavailable (hr=0x%08lX); logging speech only", (unsigned long)hr);
        }
    }

    WriteTranscript("backend", ActiveSpeechBackend());

    while (true) {
        SpeechJob job;
        {
            std::unique_lock lock(g_mutex);
            g_cv.wait(lock, [] { return !g_queue.empty() || !g_running.load(); });
            if (g_queue.empty() && !g_running.load()) break;
            job = std::move(g_queue.front());
            g_queue.pop_front();
        }

        if (job.kind == SpeechJob::Kind::Stop) {
            if (using_prism && prism_backend) {
                (void)prism.backend_stop(prism_backend);
            } else if (sapi_voice) {
                sapi_voice->Speak(nullptr, SPF_PURGEBEFORESPEAK | SPF_ASYNC, nullptr);
            }
            continue;
        }

        if (using_prism && prism_backend) {
            PrismError err = prism.backend_output(prism_backend, job.text.c_str(), job.interrupt);
            if (err != PRISM_OK) {
                err = prism.backend_speak(prism_backend, job.text.c_str(), job.interrupt);
            }
            if (err != PRISM_OK) {
                LOGW("access: Prism speak error: %s", prism.error_string(err));
            }
        } else if (sapi_voice) {
            std::wstring w = Utf8ToWide(job.text);
            if (!w.empty()) {
                DWORD flags = SPF_ASYNC | SPF_IS_NOT_XML | (job.interrupt ? SPF_PURGEBEFORESPEAK : 0);
                sapi_voice->Speak(w.c_str(), flags, nullptr);
            }
        }
    }

    if (sapi_voice) {
        sapi_voice->Release();
        sapi_voice = nullptr;
    }
    if (prism_backend) {
        prism.backend_free(prism_backend);
        prism_backend = nullptr;
    }
    if (prism_ctx) {
        prism.shutdown(prism_ctx);
        prism_ctx = nullptr;
    }
    prism.Unload();
    if (SUCCEEDED(hr_com)) CoUninitialize();
}

void EnqueueSpeak(const std::string& text, bool interrupt) {
    {
        std::lock_guard lock(g_mutex);
        // Keep queue responsive: an interrupting utterance drops older queued speech.
        if (interrupt) g_queue.clear();
        else if (g_queue.size() > 16) g_queue.pop_front();
        g_queue.push_back({SpeechJob::Kind::Speak, text, interrupt});
    }
    g_cv.notify_one();
}

}  // namespace

std::string SanitizeText(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    size_t i = 0;
    while (i < raw.size()) {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        // Strip EA control/escape sequences: 0x1B .. or 0x01..0x08 color/style bytes
        if (c == 0x1B) {
            i++;
            while (i < raw.size() && raw[i] != 'm' && raw[i] != ']') i++;
            if (i < raw.size()) i++;
            continue;
        }
        // Strip HTML/EA angle-bracket tags like <COLOR=...> or <B>
        if (c == '<') {
            size_t close = raw.find('>', i + 1);
            if (close != std::string::npos && close - i < 40) {
                i = close + 1;
                continue;
            }
        }
        // Strip EA ~X~ or ^X^ inline control tags (common in EA FE strings)
        if (c == '~' && i + 2 < raw.size()) {
            size_t close = raw.find('~', i + 1);
            if (close != std::string::npos && close - i <= 24) {
                i = close + 1;
                continue;
            }
        }
        // Replace literal escaped "\n", "\r", "\t" sequences from EA loc strings
        if (c == '\\' && i + 1 < raw.size() && (raw[i + 1] == 'n' || raw[i + 1] == 'r' || raw[i + 1] == 't')) {
            if (!out.empty() && out.back() != ' ') out.push_back(' ');
            i += 2;
            continue;
        }
        // Replace newline / tab / carriage return with a clean pause/space
        if (c == '\r' || c == '\n' || c == '\t') {
            if (!out.empty() && out.back() != ' ') out.push_back(' ');
            i++;
            continue;
        }
        // Skip non-printable ASCII control bytes
        if (c < 0x20 || c == 0x7F) {
            i++;
            continue;
        }
        // Collapse repeated spaces
        if (c == ' ' && (out.empty() || out.back() == ' ')) {
            i++;
            continue;
        }
        out.push_back(static_cast<char>(c));
        i++;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

void SpeechInit() {
    if (g_initialized.exchange(true)) return;
    OpenTranscriptLog();
    g_running.store(true);
    g_worker = std::thread(WorkerLoop);
    if (g_access_enabled) {
        Speak("MVP Baseball 2005 Access ready. Press F5 to read the screen, F12 for help, or hold View on a controller for Accessibility Mode.",
              false, "system", true);
    }
}

void SpeechShutdown() {
    if (!g_initialized.exchange(false)) return;
    g_running.store(false);
    g_cv.notify_all();
    if (g_worker.joinable()) g_worker.join();
    CloseTranscriptLog();
}

void Speak(const std::string& text, bool interrupt, const char* category, bool force) {
    if (!g_access_enabled) return;
    std::string clean = SanitizeText(text);
    if (clean.empty()) return;

    auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard lock(g_mutex);
        if (!force && clean == g_last_dedup_text) {
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_dedup_time).count();
            if (elapsed < kDedupWindowMs) return;
        }
        g_last_dedup_text = clean;
        g_last_dedup_time = now;
        g_last_spoken = clean;

        if (category && std::strcmp(category, "history") != 0 && std::strcmp(category, "repeat") != 0) {
            if (g_history.empty() || g_history.front() != clean) {
                g_history.push_front(clean);
                if (g_history.size() > kMaxHistory) g_history.pop_back();
            }
            g_history_pos = -1;
        }
    }

    WriteTranscript(category, clean);
    if (g_speech_muted && !force) return;
    EnqueueSpeak(clean, interrupt);
}

void SpeakNotification(const std::string& text, bool speak_now) {
    if (!g_access_enabled) return;
    std::string clean = SanitizeText(text);
    if (clean.empty()) return;
    {
        std::lock_guard lock(g_mutex);
        if (!g_notifications.empty() && g_notifications.front() == clean) {
            return;
        }
        g_notifications.push_front(clean);
        if (g_notifications.size() > kMaxHistory) g_notifications.pop_back();
        g_notify_pos = -1;
    }
    if (speak_now) {
        Speak(clean, false, "notify");
    } else {
        WriteTranscript("notify-captured", clean);
    }
}

void StopSpeech() {
    {
        std::lock_guard lock(g_mutex);
        g_queue.clear();
        g_queue.push_back({SpeechJob::Kind::Stop, {}, true});
    }
    g_cv.notify_one();
}

void RepeatLastSpeech() {
    std::string last;
    {
        std::lock_guard lock(g_mutex);
        last = g_last_spoken;
    }
    if (last.empty()) {
        Speak("Nothing spoken yet.", true, "repeat", true);
    } else {
        Speak(last, true, "repeat", true);
    }
}

void HistoryPrev() {
    std::string item;
    size_t idx = 0, total = 0;
    {
        std::lock_guard lock(g_mutex);
        total = g_history.size();
        if (total == 0) {
            item = "";
        } else {
            if (g_history_pos < 0) g_history_pos = 0;
            else if (size_t(g_history_pos + 1) < total) g_history_pos++;
            idx = size_t(g_history_pos);
            item = g_history[idx];
        }
    }
    if (total == 0) Speak("Speech history is empty.", true, "history", true);
    else Speak(item, true, "history", true);
}

void HistoryNext() {
    std::string item;
    size_t total = 0;
    {
        std::lock_guard lock(g_mutex);
        total = g_history.size();
        if (total == 0) {
            item = "";
        } else if (g_history_pos <= 0) {
            g_history_pos = 0;
            item = g_history[0];
        } else {
            g_history_pos--;
            item = g_history[size_t(g_history_pos)];
        }
    }
    if (total == 0) Speak("Speech history is empty.", true, "history", true);
    else Speak(item, true, "history", true);
}

void RepeatNotification() {
    std::string item;
    {
        std::lock_guard lock(g_mutex);
        if (!g_notifications.empty()) {
            g_notify_pos = 0;
            item = g_notifications[0];
        }
    }
    if (item.empty()) Speak("No notifications yet.", true, "notify", true);
    else Speak("Notice: " + item, true, "notify", true);
}

void NotificationPrev() {
    std::string item;
    size_t idx = 0, total = 0;
    {
        std::lock_guard lock(g_mutex);
        total = g_notifications.size();
        if (total > 0) {
            if (g_notify_pos < 0) g_notify_pos = 0;
            else if (size_t(g_notify_pos + 1) < total) g_notify_pos++;
            idx = size_t(g_notify_pos);
            item = g_notifications[idx];
        }
    }
    if (total == 0) Speak("No notifications yet.", true, "notify", true);
    else Speak("Notice " + std::to_string(idx + 1) + " of " + std::to_string(total) + ": " + item, true, "notify", true);
}

void NotificationNext() {
    std::string item;
    size_t idx = 0, total = 0;
    {
        std::lock_guard lock(g_mutex);
        total = g_notifications.size();
        if (total > 0) {
            if (g_notify_pos <= 0) g_notify_pos = 0;
            else g_notify_pos--;
            idx = size_t(g_notify_pos);
            item = g_notifications[idx];
        }
    }
    if (total == 0) Speak("No notifications yet.", true, "notify", true);
    else Speak("Notice " + std::to_string(idx + 1) + " of " + std::to_string(total) + ": " + item, true, "notify", true);
}

const char* ActiveSpeechBackend() {
    std::lock_guard lock(g_backend_mutex);
    return g_backend_name.c_str();
}

}  // namespace access
