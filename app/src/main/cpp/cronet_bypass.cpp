#include <android/log.h>
#include <dlfcn.h>
#include <jni.h>
#include <shadowhook.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#define TAG "FxxkDouyinSSL"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, TAG, __VA_ARGS__)
#define LOGD(...)                                                        \
    do {                                                                 \
        if (g_verbose_log.load(std::memory_order_relaxed)) {             \
            __android_log_print(ANDROID_LOG_DEBUG, TAG, __VA_ARGS__);    \
        }                                                                \
    } while (0)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

namespace {

using VerifyCallback = int (*)(void *ssl, uint8_t *out_alert);
using CtxSetCustomVerifyFn = void (*)(void *ctx, int mode, VerifyCallback cb);
using SslSetCustomVerifyFn = void (*)(void *ssl, int mode, VerifyCallback cb);
using SslNewFn = void *(*)(void *ctx);
using SslFreeFn = void (*)(void *ssl);
using SslGetCtxFn = void *(*)(const void *ssl);
using GetVerifyResultFn = long (*)(const void *ssl);

struct LibHooks {
    std::string lib_name;
    CtxSetCustomVerifyFn orig_ctx_set_verify = nullptr;
    SslSetCustomVerifyFn orig_ssl_set_verify = nullptr;
    SslNewFn orig_ssl_new = nullptr;
    SslFreeFn orig_ssl_free = nullptr;
    GetVerifyResultFn orig_get_verify_result = nullptr;
    SslGetCtxFn ssl_get_ctx = nullptr;
    bool tried_resolve_get_ctx = false;
};

std::mutex g_mutex;
std::unordered_map<void *, VerifyCallback> g_ctx_callbacks;
std::unordered_map<void *, VerifyCallback> g_ssl_callbacks;
std::unordered_map<void *, void *> g_ssl_to_ctx;
std::vector<LibHooks *> g_libs;
std::atomic<bool> g_verbose_log{false};
std::atomic<int> g_log_budget{20};
bool g_initialized = false;

int MyVerifyCallback(void *ssl, uint8_t *out_alert) {
    VerifyCallback orig_cb = nullptr;
    void *ctx = nullptr;

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        auto it_ssl = g_ssl_callbacks.find(ssl);
        if (it_ssl != g_ssl_callbacks.end()) {
            orig_cb = it_ssl->second;
        } else {
            auto it_ctx = g_ssl_to_ctx.find(ssl);
            if (it_ctx != g_ssl_to_ctx.end()) {
                ctx = it_ctx->second;
                auto it_cb = g_ctx_callbacks.find(ctx);
                if (it_cb != g_ctx_callbacks.end()) {
                    orig_cb = it_cb->second;
                }
            }
        }
    }

    // Fallback: resolve and call SSL_get_SSL_CTX if SSL_new wasn't intercepted
    if (!orig_cb && ssl) {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (LibHooks *lib : g_libs) {
            if (!lib->ssl_get_ctx && !lib->tried_resolve_get_ctx && lib->orig_ctx_set_verify) {
                lib->tried_resolve_get_ctx = true;
                void *handle = shadowhook_dlopen(lib->lib_name.c_str());
                if (handle) {
                    lib->ssl_get_ctx = reinterpret_cast<SslGetCtxFn>(
                        shadowhook_dlsym(handle, "SSL_get_SSL_CTX"));
                    shadowhook_dlclose(handle);
                    LOGI("Resolved %s!SSL_get_SSL_CTX = %p", lib->lib_name.c_str(), lib->ssl_get_ctx);
                }
            }
            if (lib->ssl_get_ctx) {
                ctx = lib->ssl_get_ctx(ssl);
                if (ctx) {
                    auto it_cb = g_ctx_callbacks.find(ctx);
                    if (it_cb != g_ctx_callbacks.end()) {
                        orig_cb = it_cb->second;
                        break;
                    }
                }
            }
        }
    }

    if (!orig_cb) {
        LOGW("MyVerifyCallback: orig_cb NOT FOUND for ssl=%p ctx=%p", ssl, ctx);
        return 0;
    }

    // Run original callback first so Cronet populates cert chain, OCSP, SCT, and verify state
    int ret = orig_cb(ssl, out_alert);
    if (g_log_budget.fetch_sub(1, std::memory_order_relaxed) > 0 ||
        g_verbose_log.load(std::memory_order_relaxed)) {
        LOGI("MyVerifyCallback ssl=%p ctx=%p orig_ret=%d", ssl, ctx, ret);
    }
    if (ret == 1) {
        return 0;
    }
    return ret;
}

template <size_t Index>
void CtxSetCustomVerifyProxy(void *ctx, int mode, VerifyCallback cb) {
    SHADOWHOOK_STACK_SCOPE();
    LibHooks *lib = g_libs[Index];
    if (cb && cb != MyVerifyCallback) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_ctx_callbacks[ctx] = cb;
    }
    LOGI("%s SSL_CTX_set_custom_verify ctx=%p mode=%d cb=%p", lib->lib_name.c_str(), ctx, mode, cb);
    lib->orig_ctx_set_verify(ctx, mode, MyVerifyCallback);
}

template <size_t Index>
void SslSetCustomVerifyProxy(void *ssl, int mode, VerifyCallback cb) {
    SHADOWHOOK_STACK_SCOPE();
    LibHooks *lib = g_libs[Index];
    if (cb && cb != MyVerifyCallback) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_ssl_callbacks[ssl] = cb;
    }
    LOGI("%s SSL_set_custom_verify ssl=%p mode=%d cb=%p", lib->lib_name.c_str(), ssl, mode, cb);
    lib->orig_ssl_set_verify(ssl, mode, MyVerifyCallback);
}

template <size_t Index>
void *SslNewProxy(void *ctx) {
    SHADOWHOOK_STACK_SCOPE();
    LibHooks *lib = g_libs[Index];
    void *ssl = lib->orig_ssl_new(ctx);
    if (ssl && ctx) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_ssl_to_ctx[ssl] = ctx;
    }
    return ssl;
}

template <size_t Index>
void SslFreeProxy(void *ssl) {
    SHADOWHOOK_STACK_SCOPE();
    LibHooks *lib = g_libs[Index];
    if (ssl) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_ssl_callbacks.erase(ssl);
        g_ssl_to_ctx.erase(ssl);
    }
    lib->orig_ssl_free(ssl);
}

template <size_t Index>
long GetVerifyResultProxy(const void *ssl) {
    SHADOWHOOK_STACK_SCOPE();
    LibHooks *lib = g_libs[Index];
    long res = lib->orig_get_verify_result(ssl);
    if (res != 0) {
        LOGD("%s SSL_get_verify_result ssl=%p orig=%ld -> 0", lib->lib_name.c_str(), ssl, res);
    }
    return 0;
}

void OnHookInstalled(int error_number, const char *lib_name, const char *sym_name,
                     void *sym_addr, void *new_addr, void *orig_addr, void *arg) {
    (void)sym_addr;
    (void)new_addr;
    (void)orig_addr;
    (void)arg;
    if (error_number == SHADOWHOOK_ERRNO_OK) {
        LOGI("Hooked %s!%s", lib_name, sym_name);
    } else {
        LOGW("Hook failed %s!%s errno=%d", lib_name, sym_name, error_number);
    }
}

template <size_t Index>
void InstallHooksForLib(const char *lib_name) {
    auto *lib = new LibHooks();
    lib->lib_name = lib_name;
    g_libs.push_back(lib);

    shadowhook_hook_sym_name_callback(
        lib_name, "SSL_CTX_set_custom_verify",
        reinterpret_cast<void *>(CtxSetCustomVerifyProxy<Index>),
        reinterpret_cast<void **>(&lib->orig_ctx_set_verify),
        OnHookInstalled, lib);

    shadowhook_hook_sym_name_callback(
        lib_name, "SSL_set_custom_verify",
        reinterpret_cast<void *>(SslSetCustomVerifyProxy<Index>),
        reinterpret_cast<void **>(&lib->orig_ssl_set_verify),
        OnHookInstalled, lib);

    shadowhook_hook_sym_name_callback(
        lib_name, "SSL_new",
        reinterpret_cast<void *>(SslNewProxy<Index>),
        reinterpret_cast<void **>(&lib->orig_ssl_new),
        OnHookInstalled, lib);

    shadowhook_hook_sym_name_callback(
        lib_name, "SSL_free",
        reinterpret_cast<void *>(SslFreeProxy<Index>),
        reinterpret_cast<void **>(&lib->orig_ssl_free),
        nullptr, lib);

    shadowhook_hook_sym_name_callback(
        lib_name, "SSL_get_verify_result",
        reinterpret_cast<void *>(GetVerifyResultProxy<Index>),
        reinterpret_cast<void **>(&lib->orig_get_verify_result),
        OnHookInstalled, lib);
}

void InitNativeHooks(bool verbose_log) {
    g_verbose_log.store(verbose_log, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_initialized) {
        return;
    }
    g_initialized = true;

    int sh_ret = shadowhook_init(SHADOWHOOK_MODE_SHARED, false);
    if (sh_ret != 0) {
        LOGE("shadowhook_init failed: %d", sh_ret);
        return;
    }

    InstallHooksForLib<0>("libttboringssl.so");
    InstallHooksForLib<1>("libsscronet.so");
    InstallHooksForLib<2>("libcronet.so");
    InstallHooksForLib<3>("libssl.so");

    LOGI("FxxkDouyinSSL native hooks armed (verbose=%d)", verbose_log ? 1 : 0);
}

}  // namespace

extern "C" JNIEXPORT void JNICALL
Java_com_fxxkdouyinssl_hook_HookEntry_nativeInit(JNIEnv *env, jclass clazz, jboolean verboseLog) {
    (void)env;
    (void)clazz;
    InitNativeHooks(verboseLog == JNI_TRUE);
}

JNIEXPORT jint JNI_OnLoad(JavaVM *vm, void *reserved) {
    (void)vm;
    (void)reserved;
    return JNI_VERSION_1_6;
}
