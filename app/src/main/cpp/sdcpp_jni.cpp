// Ponko · (c) 2026 visitor257 · MIT License · github.com/visitor257/Ponko
// sdcpp_jni.cpp — Ponko 自编 stable-diffusion.cpp 的 JNI 桥
// 目标：把 sd.cpp 的 C API 暴露给 Kotlin（可控线程数 / 采样器 / 调度器 / LoRA / 量化类型 / 取消）
#include <jni.h>
#include <android/log.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <utility>
#include <vector>

#include "stable-diffusion.h"

// 视频帧要走文件而不是 JNI 数组：一帧 832x480 RGB 就是 1.2 MB，33 帧一次性
// NewByteArray + SetByteArrayRegion 会把手机那点内存挤爆（本机出图时 RSS 已到 7 GB）。
// 这里把每帧编码成 PNG 落盘，Kotlin 只拿到一组路径，播放时按需解码 —— 峰值内存只有一帧。
//
// stb_image_write 在 sd.cpp 里已有但没有任何 TU 定义过 IMPLEMENTATION，
// 所以在这里实例化一次；它只提供静态函数，不会和其它 .so 抢符号。
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "sd/thirdparty/stb_image_write.h"

#define TAG "PonkoSd"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

namespace {

JavaVM* g_vm = nullptr;

struct SdHandle {
    sd_ctx_t* ctx = nullptr;
    jobject   cb  = nullptr;    // StepCallback（GlobalRef）
    jmethodID cb_mid = nullptr; // onStep(IIZ)V
    jobject   pcb = nullptr;    // PreviewCallback（GlobalRef）
    jmethodID pcb_mid = nullptr; // onPreview(III[B)V
    std::atomic<bool> cancelled{false};

    // ---- 进度回调的"这是哪个阶段" ----
    //
    // sd.cpp 的 sd_progress_cb 是**全局唯一**的，而它被两处复用：
    //   · 采样循环      diffusion_engine.cpp  pretty_progress(step, total_steps)
    //   · 权重加载      model_loader.cpp      pretty_bytes_progress(张量数, 总张量数)
    //
    // 更麻烦的是权重是**惰性**加载的（mmap）：真正的 materialize 发生在
    // 第一次推理内部，所以那段张量进度也走我们这个回调。
    //
    // 结果：不做区分的话，日志里"加载 178 个张量"和"采样第 3 步"长得一模一样，
    // 用户和我都以为是采样步数 —— 2026-10-25 issue #3 就是这么被误读的。
    //
    // 判别依据：采样进度报告的总数**就等于请求的步数**，而加载进度报告的是
    // 某个文件的张量数（几十到几百）。用 req_steps 比对即可。
    // 一旦匹配上就锁存 sampling_started，避免"某文件恰好也有 N 个张量"在采样开始后误判。
    int  req_steps        = 0;
    bool sampling_started = false;
};

SdHandle* g_active = nullptr;  // 同时只允许一个生成（进度回调是全局的）

// 最近一次 new_sd_ctx 的参数字符串（供 Kotlin 写进日志文件，方便定位加载失败）
std::string g_last_dump;

// ==================== sd.cpp 日志回传 ====================
//
// 为什么必须做这件事：sd.cpp 的所有 LOG_WARN / LOG_ERROR 都走 sd_set_log_callback，
// 而那个回调默认是 nullptr（util.cpp:595）。不注册，消息就被 if (sd_log_cb) 直接丢掉，
// 连 logcat 都进不去。于是这些最关键的诊断信息一条都到不了任何人手里：
//
//   skip incompatible LoRA tensor |x|: model shape = [...], LoRA shape = [...]
//   model manager skipping direct lora application to row-split tensors
//   required lora load failed: ...
//
// 结果就是「LoRA 挂上去了、出图不对」，从外部完全看不出是张量被跳过、还是根本没加载。
//
// 只收 WARN 和 ERROR：INFO 级别每条张量都要打一行（sd3 有几百个），会把有用的淹掉。
// 环形缓冲 + 去重，避免同一个警告重复几百遍撑爆日志文件。
constexpr size_t kMaxWarnLines = 40;

// 加载阶段改收全部 INFO。
//
// 出图时只收 WARN/ERROR 是对的（一条一步的 INFO 会淹掉有用的），但**加载失败时
// 一句 WARN 都没有**：sd.cpp 的 init() 在缺张量、形状不符、后端分配失败这些情况下
// 打的是 LOG_ERROR，可它打完直接 return false；而 App 侧只有出图路径会把这些行刷进
// 日志，加载路径从来不刷 —— 于是失败现场只剩一句 "new_sd_ctx returned 0"，等于没有信息。
//
// 加载期间捕获全部 INFO 还多一个好处：能看到 "Version: PixArt" 那一行，
// 直接确认版本探测有没有命中。失败时全量交给用户，成功时只留 LoRA 相关的（和出图一致）。
std::atomic<bool> g_capture_all{false};
constexpr size_t kMaxCaptureAllLines = 200;

std::mutex g_log_mutex;
std::vector<std::string> g_warn_lines;
std::set<std::string> g_warn_seen;

// 切到全量捕获。清掉上一轮残留，免得把上次出图的警告混进来。
void set_capture_all(bool on) {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (on) {
        g_warn_lines.clear();
        g_warn_seen.clear();
    }
    g_capture_all.store(on, std::memory_order_release);
}

// 加载成功后把 INFO 级别的行丢掉，只留 WARN/ERROR —— 出图期间不该带着几十行加载 INFO。
void drop_captured_info() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    auto it = std::remove_if(g_warn_lines.begin(), g_warn_lines.end(),
                             [](const std::string& s) { return s.rfind("I: ", 0) == 0; });
    g_warn_lines.erase(it, g_warn_lines.end());
    // 去重集合里存的是去掉级别前缀的原文，和 g_warn_lines 的元素不是同一形态，
    // 这里没法逐个回填，直接清空即可：最坏后果是同一条 WARN 在之后多出现一次。
    g_warn_seen.clear();
}

void sd_log_trampoline(enum sd_log_level_t level, const char* text, void* /*data*/) {
    if (text == nullptr) return;
    // 默认只收 WARN/ERROR，但有些 INFO 是「某个功能到底有没有生效」的唯一答案。
    // 它们都不含 "lora"，如果只按 lora 过滤就会整条丢掉 —— 参考图那次就是这么漏的：
    // 日志里既看不到 EDIT mode 也看不到预设名，于是「没传参考图」和「传了但模型没理」
    // 在报告里长得一模一样，只能靠猜。
    //
    // 目前需要放行的 INFO：
    //   lora                        ← runtime_lora_models: / (N / M) LoRA tensors have been applied
    //   preset / reference images    ← Using 'krea2_ostris_edit' preset for reference images
    //   edit mode                    ← EDIT mode（参考图确实进了编码流程）
    bool interesting = level >= SD_LOG_WARN;
    const bool capture_all = g_capture_all.load(std::memory_order_acquire);
    if (!interesting && capture_all) {
        // 加载期间全收：失败时这就是唯一能说明「哪个张量缺了/形状不对」的来源
        interesting = level >= SD_LOG_INFO;
    }
    if (!interesting && level == SD_LOG_INFO) {
        std::string lower(text);
        for (auto& c : lower) c = static_cast<char>(::tolower(static_cast<unsigned char>(c)));
        static const char* const kKeepSubstrings[] = {
            "lora",
            "preset",
            "reference image",
            "edit mode",
            // 采样缓存的三行结论（"EasyCache skipped 7/20 steps" /
            // "completed without skipping steps" / "requested but not supported
            // for this model type"）是**唯一**能判断缓存到底有没有生效的证据：
            // 光看耗时猜不准，warmup 8 步 + 6 步采样时它本来就不跳。
            "cache",
        };
        for (const char* needle : kKeepSubstrings) {
            if (lower.find(needle) != std::string::npos) {
                interesting = true;
                break;
            }
        }
    }
    if (!interesting) return;
    std::string line(text);
    // 去掉末尾换行，日志文件里每行一条更整齐
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
    if (line.empty()) return;

    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (!g_warn_seen.insert(line).second) return;  // 同一条只留一次
    // 加载失败现场动辄几百行（每个缺的张量一行），40 行的出图上限会把真正的原因挤掉
    const size_t cap = capture_all ? kMaxCaptureAllLines : kMaxWarnLines;
    if (g_warn_lines.size() >= cap) return;
    const char* tag = level == SD_LOG_ERROR ? "E: " : (level == SD_LOG_WARN ? "W: " : "I: ");
    g_warn_lines.push_back(tag + line);
    __android_log_print(level == SD_LOG_ERROR ? ANDROID_LOG_ERROR : ANDROID_LOG_WARN,
                        TAG, "sd.cpp %s", line.c_str());
}

/** 取出并清空累积的警告。Kotlin 在每次出图结束时调用，写进 DRAW 日志。 */
std::string take_warn_lines() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_warn_lines.empty()) return "";
    std::string out;
    for (const auto& l : g_warn_lines) {
        if (!out.empty()) out += "\n";
        out += l;
    }
    g_warn_lines.clear();
    g_warn_seen.clear();
    return out;
}


const char* jstr(JNIEnv* env, jstring s, std::string& holder) {
    if (s == nullptr) return nullptr;
    const char* c = env->GetStringUTFChars(s, nullptr);
    holder.assign(c ? c : "");
    env->ReleaseStringUTFChars(s, c);
    return holder.c_str();
}

// 进度回调：由 native 推理线程调用 → 需要 attach 到 JVM
//
// 这里要把**采样进度**和**权重加载进度**区分开（两者共用同一个全局回调）。
// 判据见 SdHandle 的注释：报告的总数 == 请求的采样步数 → 这是采样。
void progressTrampoline(int step, int steps, float /*time*/, void* data) {
    SdHandle* h = static_cast<SdHandle*>(data);
    if (!h || !h->cb || !h->cb_mid) return;
    if (h->cancelled.load()) return;

    // steps 是本次回调报告的总数：
    //   == req_steps  → 采样循环
    //   != req_steps  → 某个模型文件的张量加载
    // 锁存：采样一旦开始就不再回到加载态，避免采样中途某个数恰好相等时误判。
    if (h->req_steps > 0 && steps == h->req_steps) {
        h->sampling_started = true;
    }
    const bool sampling = h->sampling_started;

    JNIEnv* env = nullptr;
    bool attached = false;
    if (g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (g_vm->AttachCurrentThread(&env, nullptr) != JNI_OK || env == nullptr) return;
        attached = true;
    }
    env->CallVoidMethod(h->cb, h->cb_mid,
                        static_cast<jint>(step), static_cast<jint>(steps),
                        sampling ? JNI_TRUE : JNI_FALSE);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (attached) g_vm->DetachCurrentThread();
}

// 实时预览回调：native 推理线程每步调用一次。frames 指向的内存回调返回后立即释放，
// 必须当场拷成 jbyteArray 抛给 Kotlin。
void previewTrampoline(int step, int frame_count, sd_image_t* frames, bool /*is_noisy*/, void* data) {
    SdHandle* h = static_cast<SdHandle*>(data);
    if (!h || !h->pcb || !h->pcb_mid) return;
    if (h->cancelled.load()) return;
    if (frames == nullptr || frame_count <= 0) return;
    const sd_image_t& im = frames[0];
    if (im.data == nullptr || im.width == 0 || im.height == 0 || im.channel != 3) return;

    JNIEnv* env = nullptr;
    bool attached = false;
    if (g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (g_vm->AttachCurrentThread(&env, nullptr) != JNI_OK || env == nullptr) return;
        attached = true;
    }
    const jsize n = static_cast<jsize>(im.width * im.height * 3u);
    jbyteArray arr = env->NewByteArray(n);
    if (arr != nullptr) {
        env->SetByteArrayRegion(arr, 0, n, reinterpret_cast<const jbyte*>(im.data));
        env->CallVoidMethod(h->pcb, h->pcb_mid, static_cast<jint>(step),
                            static_cast<jint>(im.width), static_cast<jint>(im.height), arr);
        env->DeleteLocalRef(arr);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (attached) g_vm->DetachCurrentThread();
}

}  // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* /*reserved*/) {
    g_vm = vm;
    // 注册 sd.cpp 的日志回调：不注册的话 WARN/ERROR 全被 util.cpp 的 if (sd_log_cb) 丢掉。
    // 放在 OnLoad 里一次注册即可 —— 回调是全局的，与具体 ctx 无关。
    sd_set_log_callback(sd_log_trampoline, nullptr);
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_litertchat_app_draw_SdCppEngine_nativeInfo(JNIEnv* env, jobject /*thiz*/) {
    std::string info = std::string("sd.cpp ") + sd_version() + " | " + sd_get_system_info();
    return env->NewStringUTF(info.c_str());
}

// 最近一次 new_sd_ctx 用的完整参数（失败时写进日志文件用）
extern "C" JNIEXPORT jstring JNICALL
Java_com_litertchat_app_draw_SdCppEngine_nativeLastParams(JNIEnv* env, jobject /*thiz*/) {
    return env->NewStringUTF(g_last_dump.c_str());
}

// 取走自上次调用以来 sd.cpp 报的 WARN/ERROR（每行一条），取完即清空。
// Kotlin 在每次出图结束（成功或失败）时调用，拼进 DRAW 诊断日志。
extern "C" JNIEXPORT jstring JNICALL
Java_com_litertchat_app_draw_SdCppEngine_nativeTakeWarnings(JNIEnv* env, jobject /*thiz*/) {
    return env->NewStringUTF(take_warn_lines().c_str());
}

// nativeRefImagePreset(handle) -> 模型自带的参考图预设名；不支持参考图时返回 null。
//
// 由界面用它决定要不要显示「参考图」入口。硬编码家族列表在 Kotlin 里迟早会和 sd.cpp
// 漂移（比如 FLUX 家族里只有 Kontext 变体接受参考图），所以直接问 native。
// 参考图交给没有预设的架构是有害的：pass_to_dit 默认 true，会在模型没预期的情况下
// 改变图结构。
extern "C" JNIEXPORT jstring JNICALL
Java_com_litertchat_app_draw_SdCppEngine_nativeRefImagePreset(JNIEnv* env, jobject /*thiz*/, jlong handle) {
    SdHandle* h = reinterpret_cast<SdHandle*>(handle);
    if (h == nullptr || h->ctx == nullptr) return nullptr;
    const char* preset = sd_get_default_ref_image_preset(h->ctx);
    if (preset == nullptr || preset[0] == '\0') return nullptr;
    return env->NewStringUTF(preset);
}

// nativeListDevices() -> "name\tdescription\n..."（ggml 后端设备清单；没有设备时返回空串）
extern "C" JNIEXPORT jstring JNICALL
Java_com_litertchat_app_draw_SdCppEngine_nativeListDevices(JNIEnv* env, jobject /*thiz*/) {
    const size_t need = sd_list_devices(nullptr, 0);
    if (need == 0) return env->NewStringUTF("");
    std::vector<char> buf(need + 1, '\0');
    sd_list_devices(buf.data(), buf.size());
    return env->NewStringUTF(buf.data());
}

// 槽位顺序（与 Kotlin 侧 SdCppEngine.SLOT_KEYS 一一对应）
enum SlotIndex {
    SLOT_MODEL = 0,       // 单文件 all-in-one -> model_path
    SLOT_DIFFUSION,       // DiT/UNet 单独文件 -> diffusion_model_path
    SLOT_HIGH_NOISE,      // 高噪扩散模型
    SLOT_UNCOND,          // 无条件扩散模型
    SLOT_CLIP_L,
    SLOT_CLIP_G,
    SLOT_CLIP_VISION,
    SLOT_T5XXL,
    SLOT_LLM,
    SLOT_LLM_VISION,
    SLOT_VAE,
    SLOT_AUDIO_VAE,
    SLOT_TAESD,           // 可选：TAESD 小自编码器（替代 VAE 做编解码，CPU 出图更快）
    // 可选：外部 tokenizer.json。MOSS-Image / Lens / PiD 没有内置词表回退，
    // sd.cpp 在 LLMEmbedder 里对这三个架构直接 throw，必须由这里给文件。
    // 追加在末尾而不是插到 llm 旁边：已有模型集按位置存，插中间会让它们全部错位。
    SLOT_TOKENIZER,
    // 可选：额外的文本连接器权重 -> embeddings_connectors_path。
    // 目前只有 H3-Image 系列用得上：Qwen3-VL-4B 编码器必须配 P-H3-Image 的
    // text connector，Qwen3-VL-32B 则不需要。同样追加在末尾。
    SLOT_CONNECTOR,
    SLOT_COUNT
};

// nativeCreate(modelPath, vaePath, nThreads, wtype, flashAttn, backend, slots, prediction) -> handle
//
// backend：ggml 后端/设备名（如 "CPU" / "Vulkan0" / "vulkan"），空串或 null = 交给 sd.cpp 自动挑。
// 显式传值会关掉 sd.cpp 的 auto_fit，行为更可控（选 CPU 就真是 CPU）。
//
// slots：模型槽位路径数组，按 SlotIndex 顺序给槽位文件路径（当前 15 项）；
// 元素可以为 null / 空串（表示该槽位不填）。传 null = 走旧的两参数路径（单文件 + 可选 VAE）。
extern "C" JNIEXPORT jlong JNICALL
Java_com_litertchat_app_draw_SdCppEngine_nativeCreate(
        JNIEnv* env, jobject /*thiz*/,
        jstring modelPath, jstring vaePath, jint nThreads, jint wtype, jboolean flashAttn,
        jstring backend, jobjectArray slots, jint prediction) {
    std::string model, vae, backendStr;
    jstr(env, modelPath, model);
    jstr(env, vaePath, vae);
    jstr(env, backend, backendStr);
    if (modelPath == nullptr && slots == nullptr) return 0;

    // 槽位路径（std::string 持有内容，new_sd_ctx 期间必须有效）
    std::vector<std::string> slotStr(SLOT_COUNT);
    std::vector<const char*> slotPtr(SLOT_COUNT, nullptr);
    if (slots != nullptr) {
        const jsize n = env->GetArrayLength(slots);
        for (jsize i = 0; i < n && i < SLOT_COUNT; ++i) {
            jstring js = static_cast<jstring>(env->GetObjectArrayElement(slots, i));
            if (js == nullptr) continue;
            const char* cs = env->GetStringUTFChars(js, nullptr);
            if (cs != nullptr && cs[0] != '\0') {
                slotStr[i] = cs;
                slotPtr[i] = slotStr[i].c_str();
            }
            if (cs != nullptr) env->ReleaseStringUTFChars(js, cs);
            env->DeleteLocalRef(js);
        }
        bool any = false;
        for (int i = 0; i < SLOT_COUNT; ++i) if (slotPtr[i] != nullptr) any = true;
        if (!any) return 0;
    }

    sd_ctx_params_t p;
    sd_ctx_params_init(&p);
    const char* modelPathC = slotPtr[SLOT_MODEL] != nullptr ? slotPtr[SLOT_MODEL]
                           : (model.empty() ? nullptr : model.c_str());
    const char* vaePathC   = slotPtr[SLOT_VAE] != nullptr ? slotPtr[SLOT_VAE]
                           : (vae.empty() ? nullptr : vae.c_str());
    p.model_path            = modelPathC;
    p.diffusion_model_path  = slotPtr[SLOT_DIFFUSION];
    p.high_noise_diffusion_model_path = slotPtr[SLOT_HIGH_NOISE];
    p.uncond_diffusion_model_path     = slotPtr[SLOT_UNCOND];
    p.clip_l_path           = slotPtr[SLOT_CLIP_L];
    p.clip_g_path           = slotPtr[SLOT_CLIP_G];
    p.clip_vision_path      = slotPtr[SLOT_CLIP_VISION];
    p.t5xxl_path            = slotPtr[SLOT_T5XXL];
    p.llm_path              = slotPtr[SLOT_LLM];
    p.llm_vision_path       = slotPtr[SLOT_LLM_VISION];
    p.vae_path              = vaePathC;
    p.audio_vae_path        = slotPtr[SLOT_AUDIO_VAE];
    // TAESD：非空即启用（sd.cpp 里加载成功就把编解码换成 TAE，不再走上面的 vae_path）。
    // 需要含编码器 + 解码器的完整权重——图生图要用编码器，纯解码器权重在 Kotlin 侧就被拦下了。
    p.taesd_path            = slotPtr[SLOT_TAESD];
    // 外部 tokenizer.json。MOSS-Image / Lens / PiD 必需 —— 这三个架构没有内置词表回退，
    // sd.cpp 的 LLMEmbedder 在 tokenizers.has(MAIN) 为假时直接 throw。
    // 其余架构留空即可，它们会走 src/tokenizers/vocab 里内嵌的词表。
    p.tokenizer             = slotPtr[SLOT_TOKENIZER];
    // 额外的文本连接器（H3-Image 配 4B 编码器时才需要）。
    p.embeddings_connectors_path = slotPtr[SLOT_CONNECTOR];
    p.n_threads    = (nThreads > 0) ? nThreads : sd_get_num_physical_cores();
    // wtype < 0 表示「保持模型原样」——此时【不能】覆盖，保留 sd_ctx_params_init 给的
    // SD_TYPE_COUNT。实测把 -1 强转成 sd_type_t 会让 sd.cpp 内部查表越界，native 直接崩溃。
    if (wtype >= 0) p.wtype = static_cast<enum sd_type_t>(wtype);
    p.enable_mmap  = true;
    // 后端：非空则显式指定（同时关掉 auto_fit），空则保持 sd.cpp 默认（自动挑设备）
    if (!backendStr.empty()) p.backend = backendStr.c_str();
    // GPU 后端要关掉 conv_direct 的自动探测。
    // sd_probe_conv_direct 会为 Vulkan 额外建一个 probe graph 并在上面真跑一次 conv 比速度；
    // 在 Adreno 650（Vulkan 1.1 / 驱动 2020-09）上这一步直接 SIGSEGV：
    //   pc = 0x0，崩在 ggml_backend_buft_alloc_buffer_n —— 空函数指针，
    //   调用栈 sd_probe_conv_direct -> sd_run_backend_probe -> ggml_backend_alloc_ctx_tensors。
    // 表现是「后端选 GPU 一点加载就闪退」。conv_direct_mode="off" 让 conv_direct_for() 直接
    // 返回、跳过探测，代价只是 UNet/VAE 少一条 direct conv 优化；CPU 路径保持 auto 不动。
    if (backendStr.find("ulkan") != std::string::npos) p.conv_direct_mode = "off";
    // ⚠ 下面两个开关是给「2020 年的 Adreno 老驱动」排障用的，**默认必须关**：
    // 禁 f16 会让所有 GPU 掉到 fp32 累加（实测慢一大截），强制 MMVQ 会让大 matmul
    // 全走 vec 内核（同样更慢）。当初为了在 Adreno 650 / 驱动 0502 上试通 Vulkan
    // 是无条件打开的，若原样发版等于把所有正常 GPU 一起拖慢。
    //
    // 865 那台的最终结论是驱动层（kgsl）死锁，这条路本来就没通 —— 所以这里只保留
    // 「排查时开启」的能力，不重编 APK 也能开：系统属性优先，环境变量兜底。
    //   adb shell setprop debug.ponko.vk_legacy 1   （改完要 force-stop 再启动）
    char legacyProp[PROP_VALUE_MAX] = {0};
    __system_property_get("debug.ponko.vk_legacy", legacyProp);
    const char* legacyEnv = getenv("PONKO_VK_LEGACY_ADRENO");
    const bool legacyAdrenoWorkaround =
        legacyProp[0] == '1' || (legacyEnv != nullptr && legacyEnv[0] == '1');
    if (backendStr.find("ulkan") != std::string::npos && legacyAdrenoWorkaround) {
        // matmul_quant_f32_f16acc_aligned_1 在 Vulkan 1.1 老驱动上链接失败 → ggml_abort
        setenv("GGML_VK_DISABLE_F16", "1", 0);
        // 关掉 f16 后换成 matmul_quant_f32_aligned_1 照样失败 → 整类改走 MMVQ
        setenv("GGML_VK_FORCE_MMVQ", "1", 0);
        LOGI("vulkan: legacy Adreno workaround ON (f16 off + force mmvq)");
    }
    // 两个 FlashAttention 都要开：flash_attn 影响 CLIP，diffusion_flash_attn 影响 UNet（算力主体）。
    // 实测不开比开慢约 28%（6 步 125s vs 98s）。注意 sd_ctx_params_init 默认都是 false。
    const bool fa = (flashAttn == JNI_TRUE);
    p.flash_attn           = fa;
    p.diffusion_flash_attn = fa;
    p.lora_apply_mode = LORA_APPLY_AUTO;
    // 预测参数化覆盖：<0 = 不碰，保持 sd_ctx_params_init 给的 PREDICTION_COUNT（自动判定）。
    // 为什么需要手动覆盖：sd.cpp 的自动判定只认「GGUF 里有没有 edm_vpred.sigma_max 这个张量」
    // （sd.cpp model/integrations/sd.cpp）。cosXL / SD2-v 这类模型的转换过程一旦丢掉该张量，
    // 就会被当成 eps 跑 —— 不崩、不报错，只是出图糊成一片。issue #3 里
    // "edm sampler for cosxl" 本质就是这个：EDM 是预测参数化，与采样器正交。
    // 同时挡越界：强转一个不在枚举里的值会让 sd.cpp 的 switch 落到预期之外的分支。
    if (prediction >= 0 && prediction < PREDICTION_COUNT) {
        p.prediction = static_cast<enum prediction_t>(prediction);
        LOGI("prediction override: %s (%d)", sd_prediction_name(p.prediction), (int) prediction);
    }

    char* dump = sd_ctx_params_to_str(&p);
    g_last_dump = dump ? dump : "";
    LOGI("new_sd_ctx: %s", dump ? dump : "(null)");
    if (dump) free(dump);

    // 加载期间全量捕获 sd.cpp 日志：init() 失败时它只 return false，
    // 具体原因（缺张量/形状不符/后端分配失败）全在日志里，不捕获就一律丢失。
    set_capture_all(true);
    sd_ctx_t* ctx = new_sd_ctx(&p);
    set_capture_all(false);

    if (ctx == nullptr) {
        // 这里绝不能只留一句「返回 null」：失败原因就在 g_warn_lines 里躺着，
        // 由 Kotlin 侧 takeWarnings() 取走写进 DRAW 日志。
        LOGE("new_sd_ctx returned null");
        return 0;
    }
    // 成功时把加载 INFO 丢掉，只留 WARN/ERROR，避免出图日志被几十行加载信息淹没
    drop_captured_info();
    SdHandle* h = new SdHandle();
    h->ctx = ctx;
    LOGI("ctx created: %p", static_cast<void*>(ctx));
    return reinterpret_cast<jlong>(h);
}

// nativeGenerate(handle, prompt, negative, loraPaths[], loraScales[],
//                width, height, steps, cfg, seed, sampleMethod, scheduler,
//                cb, pcb, initData, initWidth, initHeight, strength,
//                refData, refWidths, refHeights,
//                cacheMode, cacheThreshold, clipSkip) -> IntArray(ARGB)
//
// loraPaths / loraScales 等长，每个元素是一个 LoRA 及其权重；传 null 即不挂 LoRA。
// 空路径的元素会被跳过（权重跟着一起跳过，不会错位到别的条目上）。
//
// initData 非空 → 图生图（img2img）：RGB888 交错字节（每像素 3 字节，行优先，左上原点），
// sd.cpp 会把它按 request 尺寸缩放后编码进 latent，并按 strength(<1) 决定起始噪声步数。
// initData 为空 → 文生图，strength 忽略。
//
// refData 非空 → 参考图（ref_images）。**这跟 initData 不是一回事**，别混：
//   init_image 是「起始 latent 加噪后重绘」，一张，带 strength；
//   ref_images 是「作为独立 token 交给 DiT」，可以多张，强度由模型自带的
//   ref_image_preset 决定（Krea2 → krea2_ostris_edit，即 timestep 0 的 style reference）。
// 两者可以同时给，但正常情况下只需其一。
//
// cacheMode / cacheThreshold（采样缓存，见 sd_cache_mode_t）：mode 0 = 关闭，
//   1 = EasyCache（DiT），2 = UCache（UNet）。threshold <= 0 或非有限 → 交给 sd.cpp
//   按模式补默认值（EasyCache 0.2 / UCache 1.0），不是「关掉缓存」。
// clipSkip（CLIP 层截断）：<= 0 → -1 模型默认。只对 SD1.5 / SD2 / SDXL 生效。
extern "C" JNIEXPORT jintArray JNICALL
Java_com_litertchat_app_draw_SdCppEngine_nativeGenerate(
        JNIEnv* env, jobject /*thiz*/,
        jlong handle,
        jstring prompt, jstring negative,
        jobjectArray loraPaths, jfloatArray loraScales,
        jint width, jint height, jint steps, jfloat cfg, jlong seed,
        jint sampleMethod, jint scheduler,
        jobject cb, jobject pcb,
        jbyteArray initData, jint initWidth, jint initHeight, jfloat strength,
        jfloat flowShift,
        jobjectArray refData, jintArray refWidths, jintArray refHeights,
        jint cacheMode, jfloat cacheThreshold, jint clipSkip,
        jfloatArray customSigmas) {
    SdHandle* h = reinterpret_cast<SdHandle*>(handle);
    if (h == nullptr || h->ctx == nullptr) return nullptr;

    std::string sPrompt, sNeg;
    jstr(env, prompt, sPrompt);
    jstr(env, negative, sNeg);

    // ---- LoRA：数组而非单个 ----
    //
    // sd.cpp 的接口本来就是数组（sd_lora_t* + lora_count，每项带自己的 multiplier），
    // 之前这里写死成「一个 path + 一个 scale + lora_count = 1」。多 LoRA 只是把
    // JNI 这层放开，底层不需要改。
    //
    // ⚠ paths 与 scales 必须等长；长度对不上就一个都不用 —— 宁可不出效果，
    //   也不要拿错位的权重去调模型。
    //
    // 分两步是必须的：sd_lora_t.path 是 const char*，指向 loraPathStore 里的字符串。
    // 先把这个 vector 完整建好（它会重新分配，指针会失效），再取 c_str() 建 loraSpec。
    std::vector<std::string> loraPathStore;
    std::vector<sd_lora_t>   loraSpec;
    if (loraPaths != nullptr) {
        const jsize n = env->GetArrayLength(loraPaths);
        if (loraScales == nullptr || env->GetArrayLength(loraScales) != n) {
            LOGE("lora arrays mismatch: %d paths", static_cast<int>(n));
        } else {
            std::vector<jfloat> sc(static_cast<size_t>(n));
            env->GetFloatArrayRegion(loraScales, 0, n, sc.data());
            // 路径与权重**成对**收集：跳过空路径时 sc 的下标不会跟着走，
            // 分开收集会让权重错位到别的 LoRA 上
            std::vector<float> weights;
            loraPathStore.reserve(static_cast<size_t>(n));
            weights.reserve(static_cast<size_t>(n));
            for (jsize i = 0; i < n; ++i) {
                jstring js = static_cast<jstring>(env->GetObjectArrayElement(loraPaths, i));
                std::string p;
                jstr(env, js, p);
                env->DeleteLocalRef(js);
                if (p.empty()) continue;
                loraPathStore.push_back(std::move(p));
                weights.push_back(sc[static_cast<size_t>(i)]);
            }
            loraSpec.resize(loraPathStore.size());
            for (size_t i = 0; i < loraPathStore.size(); ++i) {
                loraSpec[i].is_high_noise = false;
                loraSpec[i].multiplier    = weights[i];
                loraSpec[i].path          = loraPathStore[i].c_str();
            }
            LOGI("loras: %d", static_cast<int>(loraSpec.size()));
        }
    }

    // 进度回调（全局注册，data 指向本 handle）
    if (cb != nullptr) {
        h->cb = env->NewGlobalRef(cb);
        jclass cls = env->GetObjectClass(cb);
        // 第三个参数 sampling 区分采样进度 / 权重加载进度，见 SdHandle 注释
        h->cb_mid = env->GetMethodID(cls, "onStep", "(IIZ)V");
        if (h->cb_mid == nullptr) {
            LOGE("StepCallback.onStep(IIZ)V not found");
            env->DeleteGlobalRef(h->cb);
            h->cb = nullptr;
        }
    }
    // 预览回调：每步把 latent 投影成小图（PREVIEW_PROJ 不需要额外模型）
    if (pcb != nullptr) {
        h->pcb = env->NewGlobalRef(pcb);
        jclass pcls = env->GetObjectClass(pcb);
        h->pcb_mid = env->GetMethodID(pcls, "onPreview", "(III[B)V");
        if (h->pcb_mid == nullptr) {
            LOGE("PreviewCallback.onPreview(III[B)V not found");
            env->DeleteGlobalRef(h->pcb);
            h->pcb = nullptr;
        } else {
            sd_set_preview_callback(previewTrampoline, PREVIEW_PROJ, 1, true, false, h);
        }
    } else {
        sd_set_preview_callback(nullptr, PREVIEW_NONE, 1, true, false, nullptr);
    }
    h->cancelled.store(false);
    // 每次推理都要重置阶段判定：上一次的 sampling_started 不能带过来，
    // 否则本次的权重加载会被误标成采样进度。
    h->req_steps        = steps;
    h->sampling_started = false;
    g_active = h;
    sd_set_progress_callback(progressTrampoline, h);

    sd_img_gen_params_t g;
    sd_img_gen_params_init(&g);
    g.prompt          = sPrompt.c_str();
    g.negative_prompt = sNeg.empty() ? nullptr : sNeg.c_str();
    g.width           = width;
    g.height          = height;
    g.seed            = seed;
    g.batch_count     = 1;
    g.strength        = 1.0f;
    // CLIP skip：value=N 表示文本编码器只走到第 n_layer-N 层就停（对齐 A1111 的
    // "CLIP skip N"：1 = 最后一层，2 = 倒数第二层）。**只对 CLIP-only 编码器有意义**
    // —— T5 / LLM 编码器的 resolve_clip_skip() 一律返回 0，传了也没有消费者。
    // <= 0 保持 -1 = 模型默认（SD1 取 1，SD2/SDXL 取 2）。
    g.clip_skip       = (clipSkip > 0) ? clipSkip : -1;

    // 图生图：拿到 RGB888 原始字节，指针在 generate_image 期间必须保持有效。
    // 生成结束（含失败）后统一在下方 ReleaseByteArrayElements 释放。
    jbyte* initBytes = nullptr;
    if (initData != nullptr && initWidth > 0 && initHeight > 0) {
        initBytes = env->GetByteArrayElements(initData, nullptr);
        if (initBytes != nullptr) {
            g.init_image.width   = static_cast<uint32_t>(initWidth);
            g.init_image.height  = static_cast<uint32_t>(initHeight);
            g.init_image.channel = 3;
            g.init_image.data    = reinterpret_cast<uint8_t*>(initBytes);
            // strength 夹到 (0,1)：=1 会退化成「全部重绘」（等价文生图，但白跑一遍 VAE 编码）
            float s = strength;
            if (!(s > 0.f)) s = 0.01f;
            if (s >= 1.f)   s = 0.99f;
            g.strength = s;
            LOGI("img2img: init %dx%d, strength=%.2f", initWidth, initHeight, s);
        } else {
            LOGE("img2img: GetByteArrayElements returned null");
        }
    }

    // ---- 参考图（ref_images）----
    // 每张都是 RGB888 交错字节，指针在 generate_image 期间必须有效 → 统一在函数末尾释放。
    std::vector<sd_image_t> refImages;
    std::vector<std::pair<jbyteArray, jbyte*>> refHolds;
    if (refData != nullptr) {
        const jsize refN = env->GetArrayLength(refData);
        std::vector<jint> rw(static_cast<size_t>(refN), 0);
        std::vector<jint> rh(static_cast<size_t>(refN), 0);
        if (refWidths != nullptr) env->GetIntArrayRegion(refWidths, 0, refN, rw.data());
        if (refHeights != nullptr) env->GetIntArrayRegion(refHeights, 0, refN, rh.data());
        refImages.reserve(static_cast<size_t>(refN));
        for (jsize i = 0; i < refN; ++i) {
            auto arr = static_cast<jbyteArray>(env->GetObjectArrayElement(refData, i));
            if (arr == nullptr) continue;
            jbyte* bytes    = env->GetByteArrayElements(arr, nullptr);
            const jsize len = env->GetArrayLength(arr);
            const size_t need = static_cast<size_t>(rw[i]) * static_cast<size_t>(rh[i]) * 3;
            if (bytes == nullptr || rw[i] <= 0 || rh[i] <= 0 || static_cast<size_t>(len) < need) {
                LOGE("ref image %d rejected: %dx%d, %d bytes (need %zu)", i, rw[i], rh[i], len, need);
                if (bytes != nullptr) env->ReleaseByteArrayElements(arr, bytes, JNI_ABORT);
                env->DeleteLocalRef(arr);
                continue;
            }
            sd_image_t img;
            img.width   = static_cast<uint32_t>(rw[i]);
            img.height  = static_cast<uint32_t>(rh[i]);
            img.channel = 3;
            img.data    = reinterpret_cast<uint8_t*>(bytes);
            refImages.push_back(img);
            refHolds.emplace_back(arr, bytes);
        }
        if (!refImages.empty()) {
            g.ref_images       = refImages.data();
            g.ref_images_count = static_cast<int>(refImages.size());
            LOGI("ref images: %d", static_cast<int>(refImages.size()));
        }
    }
    if (!loraSpec.empty()) {
        g.loras      = loraSpec.data();
        g.lora_count = static_cast<uint32_t>(loraSpec.size());
    }
    g.sample_params.sample_steps  = steps;
    g.sample_params.guidance.txt_cfg = cfg;
    g.sample_params.sample_method = static_cast<enum sample_method_t>(sampleMethod);
    g.sample_params.scheduler     = static_cast<enum scheduler_t>(scheduler);
    // flow_shift：flow-matching 模型（SD3、Flux、Krea2、MOSS、Fibo、Ideogram 等）的
    // 时间步偏移。sd.cpp 给每个模型族都配了默认值，传 INFINITY 就跟随那个默认
    // （sd_img_gen_params_init 里本来就是 INFINITY）。
    //
    // 约定：<= 0 或非有限值 → 跟随模型默认。用 0 表示「不指定」而不是让用户填
    // "inf"，因为界面上那个词没法输入、也不该让用户知道。
    if (std::isfinite(flowShift) && flowShift > 0.0f) {
        g.sample_params.flow_shift = flowShift;
        LOGI("flow_shift: %.3f (user)", flowShift);
    } else {
        LOGI("flow_shift: model default");
    }

    // ---- 自定义 sigma 表 ----
    //
    // sd.cpp 的一等能力（sd_sample_params_t.custom_sigmas）：给了表就完全不走
    // scheduler 计算，total_steps 自动改成 count - 1。这里只做拷贝，**不解释表的
    // 含义** —— 怎么裁、怎么拼由调用方决定，宿主的采样器列表里不因此多出任何一项。
    //
    // 指针必须在 generate_image 期间有效 → 末尾统一释放。
    jfloat* sigmaBuf = nullptr;
    if (customSigmas != nullptr) {
        const jsize sigmaN = env->GetArrayLength(customSigmas);
        if (sigmaN >= 2) {
            sigmaBuf = env->GetFloatArrayElements(customSigmas, nullptr);
            if (sigmaBuf != nullptr) {
                g.sample_params.custom_sigmas       = sigmaBuf;
                g.sample_params.custom_sigmas_count = static_cast<int>(sigmaN);
                LOGI("custom sigmas: %d points (%.4f .. %.4f)", static_cast<int>(sigmaN),
                     sigmaBuf[0], sigmaBuf[sigmaN - 1]);
            } else {
                LOGE("custom sigmas: GetFloatArrayElements returned null");
            }
        } else {
            // 一个点构不成区间；直接忽略并退回 scheduler，比悄悄出张黑图好。
            LOGE("custom sigmas rejected: %d points (need >= 2)", static_cast<int>(sigmaN));
        }
    }

    // ---- 采样缓存（EasyCache / UCache）----
    //
    // 这两者在 sd.cpp 里是**互斥的两套实现**，按模型结构分工，选错了只会退化成不缓存：
    //   EasyCache 要求 sd_version_is_dit()（SD3 / Flux / Qwen / Krea2 / MOSS / H3 …）
    //   UCache    要求 sd_version_is_unet()（SD1.5 / SD2 / SDXL）
    // 引擎自己会 LOG_WARN 一句再忽略，所以这里不按架构预判，照传。
    //
    // 阈值：sd_cache_params_init 给的是 INFINITY，看着像「永不复用」，但 sd.cpp 在
    // get_cache_reuse_threshold() 里会把 INFINITY 按模式补成 0.2 / 1.0 —— 所以
    // 「只开模式、不给阈值」本身就是可用的默认档，不必强填。
    if (cacheMode > 0) {
        g.cache.mode = static_cast<enum sd_cache_mode_t>(cacheMode);
        if (std::isfinite(cacheThreshold) && cacheThreshold > 0.0f) {
            g.cache.reuse_threshold = cacheThreshold;
        }
        LOGI("cache: mode=%d threshold=%.3f", cacheMode, g.cache.reuse_threshold);
    } else {
        LOGI("cache: disabled");
    }

    char* gdump = sd_img_gen_params_to_str(&g);
    LOGI("generate_image: %s", gdump ? gdump : "(null)");
    if (gdump) free(gdump);

    // sd.cpp 新版把"出图 + 张数"合并成一个结果对象，失败时置 nullptr 并由调用方释放。
    sd_image_generation_result_t* res = nullptr;
    bool ok = generate_image(h->ctx, &g, &res);
    const int n = (res != nullptr) ? res->count : 0;
    sd_image_t* out = (n > 0) ? &res->items[0].image : nullptr;

    jintArray result = nullptr;
    if (ok && out != nullptr && out->data != nullptr) {
        const sd_image_t& img = *out;
        const int w = static_cast<int>(img.width);
        const int hh = static_cast<int>(img.height);
        const int ch = static_cast<int>(img.channel);
        const int total = w * hh;
        std::vector<jint> px(static_cast<size_t>(total));
        for (int i = 0; i < total; ++i) {
            const uint8_t* s = img.data + static_cast<size_t>(i) * ch;
            jint r, gg, b;
            if (ch >= 3) { r = s[0]; gg = s[1]; b = s[2]; }
            else         { r = gg = b = s[0]; }
            px[static_cast<size_t>(i)] =
                static_cast<jint>(0xFF000000u | (static_cast<uint32_t>(r) << 16) |
                                  (static_cast<uint32_t>(gg) << 8) | static_cast<uint32_t>(b));
        }
        result = env->NewIntArray(total);
        env->SetIntArrayRegion(result, 0, total, px.data());
    } else {
        LOGE("generate_image failed (ok=%d, n=%d)", ok ? 1 : 0, n);
    }
    if (res != nullptr) free_sd_image_generation_result(res);

    if (initBytes != nullptr && initData != nullptr) {
        env->ReleaseByteArrayElements(initData, initBytes, JNI_ABORT);
    }
    if (sigmaBuf != nullptr && customSigmas != nullptr) {
        env->ReleaseFloatArrayElements(customSigmas, sigmaBuf, JNI_ABORT);
    }
    for (auto& hold : refHolds) {
        env->ReleaseByteArrayElements(hold.first, hold.second, JNI_ABORT);
        env->DeleteLocalRef(hold.first);
    }
    if (h->cb) { env->DeleteGlobalRef(h->cb); h->cb = nullptr; h->cb_mid = nullptr; }
    if (h->pcb) { env->DeleteGlobalRef(h->pcb); h->pcb = nullptr; h->pcb_mid = nullptr; }
    sd_set_progress_callback(nullptr, nullptr);
    sd_set_preview_callback(nullptr, PREVIEW_NONE, 1, true, false, nullptr);
    g_active = nullptr;
    return result;
}

// ==================== 视频生成 ====================
//
// sd.cpp 的两条管道是分开的：generate_image() 对 supports_video_generation 的模型
// 直接拒绝（pipeline/image.cpp 的 "cannot be run with generate_image()"），
// 视频只能走 generate_video()。参数结构是 sd_vid_gen_params_t（没有 LoRA 以外的
// 参考图那套字段的名字差异，但 init_image / end_image / ref_videos 都在）。
//
// 进度回调复用同一个全局 sd_progress_callback：加载权重与采样共用，
// 判据仍是「报告的总数 == 请求步数」，所以这里照旧设 req_steps。
// nativeSigmas(handle, steps, scheduler, width, height) -> float[]?
//
// 导出 sd.cpp 在当前参数下会用的 sigma 表，**不做任何变换**。这是给外部的原语：
// 拿到表 → 自己裁/拼 → 通过 nativeGenerate 的 customSigmas 传回来。
// 宿主自己不用它，所以这里不出现任何采样器名字。
extern "C" JNIEXPORT jfloatArray JNICALL
Java_com_litertchat_app_draw_SdCppEngine_nativeSigmas(
        JNIEnv* env, jobject /*thiz*/,
        jlong handle, jint steps, jint scheduler, jint width, jint height) {
    SdHandle* h = reinterpret_cast<SdHandle*>(handle);
    if (h == nullptr || h->ctx == nullptr) return nullptr;

    float* raw = nullptr;
    const int n = sd_get_sigmas(h->ctx, steps, width, height,
                                static_cast<enum scheduler_t>(scheduler), &raw);
    if (n <= 0 || raw == nullptr) return nullptr;

    jfloatArray out = env->NewFloatArray(n);
    if (out != nullptr) {
        env->SetFloatArrayRegion(out, 0, n, reinterpret_cast<const jfloat*>(raw));
    }
    std::free(raw);
    return out;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_litertchat_app_draw_SdCppEngine_nativeSupportsVideo(
        JNIEnv* /*env*/, jobject /*thiz*/, jlong handle) {
    SdHandle* h = reinterpret_cast<SdHandle*>(handle);
    if (h == nullptr || h->ctx == nullptr) return JNI_FALSE;
    return sd_ctx_supports_video_generation(h->ctx) ? JNI_TRUE : JNI_FALSE;
}

// nativeGenerateVideo(handle, prompt, negative, width, height, steps, cfg, seed,
//                     sampleMethod, scheduler, videoFrames, fps, outDir, cb, pcb)
//                     -> String[]（每帧 PNG 的绝对路径）
//
// 返回 null = 失败（原因在 takeWarnings() 里）。返回空数组 = 管道说成功但一帧没有，
// 这在 sd.cpp 里只可能是内部异常，也当失败处理（由 Kotlin 侧判断 size == 0）。
extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_litertchat_app_draw_SdCppEngine_nativeGenerateVideo(
        JNIEnv* env, jobject /*thiz*/,
        jlong handle,
        jstring prompt, jstring negative,
        jint width, jint height, jint steps, jfloat cfg, jlong seed,
        jint sampleMethod, jint scheduler,
        jint videoFrames, jint fps,
        jstring outDir,
        jobject cb, jobject pcb) {
    SdHandle* h = reinterpret_cast<SdHandle*>(handle);
    if (h == nullptr || h->ctx == nullptr) return nullptr;

    // 先判能力再干活：非视频模型在这里失败时只花一瞬，不必等它把权重都 mmap 一遍。
    if (!sd_ctx_supports_video_generation(h->ctx)) {
        LOGE("generate_video: loaded model is not a video model");
        return nullptr;
    }

    std::string sPrompt, sNeg, sOut;
    jstr(env, prompt, sPrompt);
    jstr(env, negative, sNeg);
    jstr(env, outDir, sOut);
    if (sOut.empty()) {
        LOGE("generate_video: empty output dir");
        return nullptr;
    }
    ::mkdir(sOut.c_str(), 0777);  // 已存在时返回 EEXIST，忽略

    if (cb != nullptr) {
        h->cb = env->NewGlobalRef(cb);
        jclass cls = env->GetObjectClass(cb);
        h->cb_mid = env->GetMethodID(cls, "onStep", "(IIZ)V");
        if (h->cb_mid == nullptr) {
            LOGE("StepCallback.onStep(IIZ)V not found");
            env->DeleteGlobalRef(h->cb);
            h->cb = nullptr;
        }
    }
    if (pcb != nullptr) {
        h->pcb = env->NewGlobalRef(pcb);
        jclass pcls = env->GetObjectClass(pcb);
        h->pcb_mid = env->GetMethodID(pcls, "onPreview", "(III[B)V");
        if (h->pcb_mid == nullptr) {
            LOGE("PreviewCallback.onPreview(III[B)V not found");
            env->DeleteGlobalRef(h->pcb);
            h->pcb = nullptr;
        } else {
            sd_set_preview_callback(previewTrampoline, PREVIEW_PROJ, 1, true, false, h);
        }
    } else {
        sd_set_preview_callback(nullptr, PREVIEW_NONE, 1, true, false, nullptr);
    }

    h->cancelled.store(false);
    h->req_steps        = steps;
    h->sampling_started = false;
    g_active = h;
    sd_set_progress_callback(progressTrampoline, h);

    sd_vid_gen_params_t g;
    sd_vid_gen_params_init(&g);
    g.prompt          = sPrompt.c_str();
    g.negative_prompt = sNeg.empty() ? nullptr : sNeg.c_str();
    g.width           = width;
    g.height          = height;
    g.seed            = seed;
    g.video_frames    = videoFrames;
    g.fps             = fps;
    g.sample_params.sample_steps     = steps;
    g.sample_params.guidance.txt_cfg = cfg;
    g.sample_params.sample_method    = static_cast<enum sample_method_t>(sampleMethod);
    g.sample_params.scheduler        = static_cast<enum scheduler_t>(scheduler);

    LOGI("generate_video: %dx%d frames=%d fps=%d steps=%d cfg=%.2f seed=%lld",
         width, height, videoFrames, fps, steps, cfg, static_cast<long long>(seed));

    sd_video_generation_result_t* res = nullptr;
    const bool ok = generate_video(h->ctx, &g, &res);
    const int n = (res != nullptr) ? res->frame_count : 0;
    LOGI("generate_video done: ok=%d frames=%d", ok ? 1 : 0, n);

    jobjectArray out = nullptr;
    if (ok && res != nullptr && n > 0 && res->frames != nullptr) {
        jclass strCls = env->FindClass("java/lang/String");
        out = env->NewObjectArray(n, strCls, nullptr);
        int written = 0;
        for (int i = 0; i < n; ++i) {
            const sd_image_t& f = res->frames[i];
            if (f.data == nullptr || f.width == 0 || f.height == 0) continue;
            // stb 只接受 1/3/4 通道；2 通道（灰度+alpha）没有对应写法，直接跳过
            if (f.channel != 1 && f.channel != 3 && f.channel != 4) continue;
            char name[32];
            std::snprintf(name, sizeof(name), "/frame_%04d.png", written);
            const std::string path = sOut + name;
            const int stride = static_cast<int>(f.width * f.channel);
            if (stbi_write_png(path.c_str(), static_cast<int>(f.width),
                               static_cast<int>(f.height), static_cast<int>(f.channel),
                               f.data, stride) == 0) {
                LOGE("frame %d: stbi_write_png failed (%s)", i, path.c_str());
                continue;
            }
            jstring js = env->NewStringUTF(path.c_str());
            env->SetObjectArrayElement(out, written, js);
            env->DeleteLocalRef(js);
            ++written;
        }
        // 写了 k 帧就把数组截到 k —— 留一堆 null 会让 Kotlin 侧多一层判空
        if (written != n) {
            jobjectArray trimmed = env->NewObjectArray(written, strCls, nullptr);
            for (int i = 0; i < written; ++i) {
                jobject s = env->GetObjectArrayElement(out, i);
                env->SetObjectArrayElement(trimmed, i, s);
                env->DeleteLocalRef(s);
            }
            env->DeleteLocalRef(out);
            out = trimmed;
        }
        LOGI("generate_video: wrote %d PNG(s) to %s", written, sOut.c_str());
    } else {
        LOGE("generate_video failed (ok=%d, frames=%d)", ok ? 1 : 0, n);
    }

    if (res != nullptr) free_sd_video_generation_result(res);

    if (h->cb) { env->DeleteGlobalRef(h->cb); h->cb = nullptr; h->cb_mid = nullptr; }
    if (h->pcb) { env->DeleteGlobalRef(h->pcb); h->pcb = nullptr; h->pcb_mid = nullptr; }
    sd_set_progress_callback(nullptr, nullptr);
    sd_set_preview_callback(nullptr, PREVIEW_NONE, 1, true, false, nullptr);
    g_active = nullptr;
    return out;
}

extern "C" JNIEXPORT void JNICALL
Java_com_litertchat_app_draw_SdCppEngine_nativeCancel(JNIEnv* /*env*/, jobject /*thiz*/, jlong handle) {
    SdHandle* h = reinterpret_cast<SdHandle*>(handle);
    if (h == nullptr) return;
    h->cancelled.store(true);
    if (h->ctx != nullptr) sd_cancel_generation(h->ctx, SD_CANCEL_ALL);
    LOGI("cancel requested");
}

extern "C" JNIEXPORT void JNICALL
Java_com_litertchat_app_draw_SdCppEngine_nativeFree(JNIEnv* env, jobject /*thiz*/, jlong handle) {
    SdHandle* h = reinterpret_cast<SdHandle*>(handle);
    if (h == nullptr) return;
    if (h->ctx != nullptr) free_sd_ctx(h->ctx);
    if (h->cb != nullptr) env->DeleteGlobalRef(h->cb);
    if (h->pcb != nullptr) env->DeleteGlobalRef(h->pcb);
    delete h;
    LOGI("ctx freed");
}
