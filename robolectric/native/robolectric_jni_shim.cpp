/*
 * Native Windows ARM64 JNI Shim for Robolectric HostRuntime (libandroid_runtime.dll)
 *
 * Bridges cross-SDK JNI registration differences (SDK 28..37+) when loading our
 * Windows ARM64 AOSP HostRuntime (libandroid_runtime.dll) inside Robolectric's
 * SdkSandboxClassLoader on Windows 11 ARM64 (aarch64).
 *
 * Key design:
 *  - HotSpot derives JavaThread* directly from the JNIEnv* address
 *    (JavaThread::thread_from_jni_env), so we NEVER pass a synthetic JNIEnv* pointer.
 *    Instead, we temporarily swap `env->functions` on the genuine HotSpot JNIEnv*
 *    for the ~5 ms duration of `libandroid_runtime.dll!JNI_OnLoad`, and restore
 *    `env->functions` via RAII before returning.
 *  - Intercepts FindClass, GetFieldID, GetStaticFieldID, GetMethodID,
 *    GetStaticMethodID, and RegisterNatives so API-version skew between Android 17
 *    HostRuntime and older SDK jars (e.g., SDK 35, 36, or <= 34) never triggers
 *    LOG_ALWAYS_FATAL_IF abort().
 *  - On SDK <= 34, also bridges registered native methods onto
 *    `org.robolectric.nativeruntime.*Natives` delegate classes.
 */

#include <windows.h>
#include <jni.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <type_traits>
#include <vector>

namespace {

using JniFnTable = std::remove_const_t<std::remove_pointer_t<decltype(JNIEnv::functions)>>;

std::mutex g_shimMutex;
const JniFnTable* g_orig = nullptr;

using FnGetMethodID = decltype(JniFnTable::GetMethodID);
using FnNewObjectV = decltype(JniFnTable::NewObjectV);
using FnNewObjectA = decltype(JniFnTable::NewObjectA);

FnGetMethodID g_realGetMethodID = nullptr;
FnNewObjectV g_realNewObjectV = nullptr;
FnNewObjectA g_realNewObjectA = nullptr;
bool g_runtimeHooksInstalled = false;

constexpr int kMaxAdaptedCtors = 64;
std::atomic<jmethodID> g_adaptedBitmapCtors[kMaxAdaptedCtors]{};
std::atomic<int> g_adaptedBitmapCtorCount{0};

void recordAdaptedBitmapCtor(jmethodID mid) {
    if (!mid) return;
    int n = g_adaptedBitmapCtorCount.load(std::memory_order_acquire);
    for (int i = 0; i < n; i++) {
        if (g_adaptedBitmapCtors[i].load(std::memory_order_relaxed) == mid) {
            return;
        }
    }
    int idx = g_adaptedBitmapCtorCount.fetch_add(1, std::memory_order_acq_rel);
    if (idx < kMaxAdaptedCtors) {
        g_adaptedBitmapCtors[idx].store(mid, std::memory_order_release);
    }
}

bool isAdaptedBitmapCtor(jmethodID mid) {
    int n = g_adaptedBitmapCtorCount.load(std::memory_order_acquire);
    if (n > kMaxAdaptedCtors) n = kMaxAdaptedCtors;
    for (int i = 0; i < n; i++) {
        if (g_adaptedBitmapCtors[i].load(std::memory_order_relaxed) == mid) {
            return true;
        }
    }
    return false;
}

// Persistent runtime hook for lazy GetMethodID calls inside libandroid_runtime.dll
// (specifically Bitmap.cpp's function-local static `gBitmap_constructorMethodID`,
// which gained a leading `jlong id` parameter in Android 17).
constexpr int kMaxAdaptedCtors7 = 64;
std::atomic<jmethodID> g_adaptedBitmapCtors7[kMaxAdaptedCtors7]{};
std::atomic<int> g_adaptedBitmapCtor7Count{0};

void recordAdaptedBitmapCtor7(jmethodID mid) {
    if (!mid) return;
    int n = g_adaptedBitmapCtor7Count.load(std::memory_order_acquire);
    for (int i = 0; i < n; i++) {
        if (g_adaptedBitmapCtors7[i].load(std::memory_order_relaxed) == mid) return;
    }
    int idx = g_adaptedBitmapCtor7Count.fetch_add(1, std::memory_order_acq_rel);
    if (idx < kMaxAdaptedCtors7) {
        g_adaptedBitmapCtors7[idx].store(mid, std::memory_order_release);
    }
}

bool isAdaptedBitmapCtor7(jmethodID mid) {
    int n = g_adaptedBitmapCtor7Count.load(std::memory_order_acquire);
    if (n > kMaxAdaptedCtors7) n = kMaxAdaptedCtors7;
    for (int i = 0; i < n; i++) {
        if (g_adaptedBitmapCtors7[i].load(std::memory_order_relaxed) == mid) return true;
    }
    return false;
}

jmethodID JNICALL Runtime_GetMethodID(JNIEnv* env, jclass clazz, const char* name, const char* sig) {
    jmethodID id = g_realGetMethodID(env, clazz, name, sig);
    if (id != nullptr) {
        return id;
    }
    if (name && sig && std::strcmp(name, "<init>") == 0 &&
        std::strcmp(sig, "(JJIIIZ[BLandroid/graphics/NinePatch$InsetStruct;Z)V") == 0) {
        env->ExceptionClear();
        jmethodID legacy8 = g_realGetMethodID(
            env, clazz, "<init>", "(JIIIZ[BLandroid/graphics/NinePatch$InsetStruct;Z)V");
        if (legacy8 != nullptr) {
            recordAdaptedBitmapCtor(legacy8);
            return legacy8;
        }
        env->ExceptionClear();
        jmethodID legacy7 = g_realGetMethodID(
            env, clazz, "<init>", "(JIIIZ[BLandroid/graphics/NinePatch$InsetStruct;)V");
        if (legacy7 != nullptr) {
            recordAdaptedBitmapCtor7(legacy7);
            return legacy7;
        }
    }
    return nullptr;
}

jobject JNICALL Runtime_NewObjectV(JNIEnv* env, jclass clazz, jmethodID methodID, va_list args) {
    if (isAdaptedBitmapCtor(methodID)) {
        (void)va_arg(args, jlong); // discard Android 17 bitmapId
        jvalue vals[8];
        vals[0].j = va_arg(args, jlong);
        vals[1].i = va_arg(args, int);
        vals[2].i = va_arg(args, int);
        vals[3].i = va_arg(args, int);
        vals[4].z = static_cast<jboolean>(va_arg(args, int));
        vals[5].l = va_arg(args, jobject);
        vals[6].l = va_arg(args, jobject);
        vals[7].z = static_cast<jboolean>(va_arg(args, int));
        return g_realNewObjectA(env, clazz, methodID, vals);
    }
    if (isAdaptedBitmapCtor7(methodID)) {
        (void)va_arg(args, jlong); // discard Android 17 bitmapId
        jvalue vals[7];
        vals[0].j = va_arg(args, jlong);
        vals[1].i = va_arg(args, int);
        vals[2].i = va_arg(args, int);
        vals[3].i = va_arg(args, int);
        vals[4].z = static_cast<jboolean>(va_arg(args, int));
        vals[5].l = va_arg(args, jobject);
        vals[6].l = va_arg(args, jobject);
        return g_realNewObjectA(env, clazz, methodID, vals);
    }
    return g_realNewObjectV(env, clazz, methodID, args);
}

void ensurePersistentRuntimeHooks(JniFnTable* jvmTable) {
    if (g_runtimeHooksInstalled || !jvmTable) {
        return;
    }

    // Pin this shim DLL in the Win32 process so GC unloading an old SdkSandboxClassLoader
    // can never unmap active JNI thunks or runtime hooks.
    HMODULE selfMod = nullptr;
    GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(&Runtime_GetMethodID),
        &selfMod);

    // Coordinate across multiple per-sandbox shim DLL instances via a process-local env var
    // so we always capture the true HotSpot function pointers rather than chaining hooks.
    wchar_t envBuf[128] = {0};
    DWORD n = GetEnvironmentVariableW(L"ROBO_ARM64_HOTSPOT_JNI_PTRS", envBuf, 128);
    if (n > 0 && n < 128) {
        wchar_t* end1 = nullptr;
        wchar_t* end2 = nullptr;
        wchar_t* end3 = nullptr;
        unsigned long long p1 = std::wcstoull(envBuf, &end1, 16);
        unsigned long long p2 = (end1 && *end1 == L',') ? std::wcstoull(end1 + 1, &end2, 16) : 0;
        unsigned long long p3 = (end2 && *end2 == L',') ? std::wcstoull(end2 + 1, &end3, 16) : 0;
        if (p1 && p2 && p3) {
            g_realGetMethodID = reinterpret_cast<FnGetMethodID>(static_cast<uintptr_t>(p1));
            g_realNewObjectV = reinterpret_cast<FnNewObjectV>(static_cast<uintptr_t>(p2));
            g_realNewObjectA = reinterpret_cast<FnNewObjectA>(static_cast<uintptr_t>(p3));
        }
    }

    if (!g_realGetMethodID) {
        g_realGetMethodID = jvmTable->GetMethodID;
        g_realNewObjectV = jvmTable->NewObjectV;
        g_realNewObjectA = jvmTable->NewObjectA;
        char narrowBuf[128];
        std::snprintf(
            narrowBuf,
            sizeof(narrowBuf),
            "%llx,%llx,%llx",
            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(g_realGetMethodID)),
            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(g_realNewObjectV)),
            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(g_realNewObjectA)));
        SetEnvironmentVariableA("ROBO_ARM64_HOTSPOT_JNI_PTRS", narrowBuf);

        DWORD oldProt = 0;
        if (VirtualProtect(jvmTable, sizeof(JniFnTable), PAGE_READWRITE, &oldProt)) {
            jvmTable->GetMethodID = &Runtime_GetMethodID;
            jvmTable->NewObjectV = &Runtime_NewObjectV;
            DWORD dummy = 0;
            VirtualProtect(jvmTable, sizeof(JniFnTable), oldProt, &dummy);
        }
    }
    g_runtimeHooksInstalled = true;
}
jclass g_dummyClass = nullptr;

jfieldID g_dummyLongField = nullptr;
jfieldID g_dummyIntField = nullptr;
jfieldID g_dummyFloatField = nullptr;
jfieldID g_dummyDoubleField = nullptr;
jfieldID g_dummyBoolField = nullptr;
jfieldID g_dummyObjField = nullptr;

jfieldID g_dummyStaticLongField = nullptr;
jfieldID g_dummyStaticIntField = nullptr;
jfieldID g_dummyStaticBoolField = nullptr;
jfieldID g_dummyStaticObjField = nullptr;

jmethodID g_dummyVoidMethod = nullptr;
jmethodID g_dummyStaticVoidMethod = nullptr;
jmethodID g_classGetNameMethod = nullptr;

jint g_sdkInt = 35;
bool g_debug = false;
std::string g_lastMissingClassName;

// --- Cross-SDK JNI signature adapter thunks (Android 17 -> SDK <= 36) ---
using FnSQLiteClose_JZ = void(JNICALL*)(JNIEnv*, jclass, jlong, jboolean);
using FnCreateProxy_ZJZ = jlong(JNICALL*)(JNIEnv*, jobject, jboolean, jlong, jboolean);
using FnSyncAndDrawFrame = jint(JNICALL*)(JNIEnv*, jobject, jlong, jlongArray, jint);
using FnPreload_I = jint(JNICALL*)(JNIEnv*, jclass);
using FnSystemPropSet = void(JNICALL*)(JNIEnv*, jobject, jstring, jstring);
using FnDecodeBitmap_14 = jobject(JNICALL*)(JNIEnv*, jobject, jlong, jobject, jboolean,
                                            jint, jint, jobject, jboolean, jint,
                                            jboolean, jboolean, jboolean, jlong,
                                            jboolean, jlong);

FnSQLiteClose_JZ g_realSQLiteClose = nullptr;
FnCreateProxy_ZJZ g_realCreateProxy = nullptr;
FnSyncAndDrawFrame g_realSyncAndDrawFrame = nullptr;
FnPreload_I g_realPreload = nullptr;
FnSystemPropSet g_realSystemPropSet = nullptr;
FnDecodeBitmap_14 g_realDecodeBitmap = nullptr;

// --- SDK <= 34 (*Natives) signature adapters ---
using FnFontFamilyBuild6 = jlong(JNICALL*)(JNIEnv*, jobject, jlong, jstring, jint, jboolean, jboolean, jint);
using FnLineBreakerInit5 = jlong(JNICALL*)(JNIEnv*, jclass, jint, jint, jboolean, jintArray, jboolean);
using FnMtAddStyleRun8 = void(JNICALL*)(JNIEnv*, jclass, jlong, jlong, jint, jint, jboolean, jint, jint, jboolean);
using FnMtBuild6 = jlong(JNICALL*)(JNIEnv*, jclass, jlong, jlong, jcharArray, jboolean, jboolean, jboolean, jboolean);
using FnPaintSetTypeface = void(JNICALL*)(JNIEnv*, jclass, jlong, jlong);
using FnPaintAscent = jfloat(JNICALL*)(JNIEnv*, jclass, jlong);
using FnPaintFontMetrics = jfloat(JNICALL*)(JNIEnv*, jclass, jlong, jobject, jboolean);
using FnPaintFontMetricsInt = jint(JNICALL*)(JNIEnv*, jclass, jlong, jobject, jboolean);
using FnPaintTextAdvC = jfloat(JNICALL*)(JNIEnv*, jclass, jlong, jcharArray, jint, jint, jint, jint, jboolean, jfloatArray, jint);
using FnPaintTextAdvS = jfloat(JNICALL*)(JNIEnv*, jclass, jlong, jstring, jint, jint, jint, jint, jboolean, jfloatArray, jint);
using FnPaintBreakC = jint(JNICALL*)(JNIEnv*, jclass, jlong, jcharArray, jint, jint, jfloat, jint, jfloatArray);
using FnPaintBreakS = jint(JNICALL*)(JNIEnv*, jclass, jlong, jstring, jboolean, jfloat, jint, jfloatArray);
using FnPaintStrBounds = void(JNICALL*)(JNIEnv*, jclass, jlong, jstring, jint, jint, jint, jobject);
using FnPaintCharBounds = void(JNICALL*)(JNIEnv*, jclass, jlong, jcharArray, jint, jint, jint, jobject);
using FnPaintHasGlyph = jboolean(JNICALL*)(JNIEnv*, jclass, jlong, jint, jstring);
using FnPaintRunAdv = jfloat(JNICALL*)(JNIEnv*, jclass, jlong, jcharArray, jint, jint, jint, jint, jboolean, jint);
using FnPaintOffsetAdv = jint(JNICALL*)(JNIEnv*, jclass, jlong, jcharArray, jint, jint, jint, jint, jboolean, jfloat);
using FnPaintGetColor = jint(JNICALL*)(JNIEnv*, jclass, jlong);
using FnTypefaceWrite = jint(JNICALL*)(JNIEnv*, jclass, jobject, jint, jlongArray);
using FnTypefaceRead = jlongArray(JNICALL*)(JNIEnv*, jclass, jobject, jint);

FnFontFamilyBuild6 g_realFontFamilyBuild = nullptr;
FnLineBreakerInit5 g_realLineBreakerInit = nullptr;
FnMtAddStyleRun8 g_realMtAddStyleRun = nullptr;
FnMtBuild6 g_realMtBuild = nullptr;
FnPaintSetTypeface g_realPaintSetTypeface = nullptr;
FnPaintAscent g_realPaintAscent = nullptr;
FnPaintAscent g_realPaintDescent = nullptr;
FnPaintFontMetrics g_realPaintFontMetrics = nullptr;
FnPaintFontMetricsInt g_realPaintFontMetricsInt = nullptr;
FnPaintTextAdvC g_realPaintTextAdvC = nullptr;
FnPaintTextAdvS g_realPaintTextAdvS = nullptr;
FnPaintBreakC g_realPaintBreakC = nullptr;
FnPaintBreakS g_realPaintBreakS = nullptr;
FnPaintStrBounds g_realPaintStrBounds = nullptr;
FnPaintCharBounds g_realPaintCharBounds = nullptr;
FnPaintHasGlyph g_realPaintHasGlyph = nullptr;
FnPaintRunAdv g_realPaintRunAdv = nullptr;
FnPaintOffsetAdv g_realPaintOffsetAdv = nullptr;
FnTypefaceWrite g_realTypefaceWrite = nullptr;
FnTypefaceRead g_realTypefaceRead = nullptr;
using FnForceSetStaticFinalField = void(JNICALL*)(JNIEnv*, jclass, jstring, jobject);
FnForceSetStaticFinalField g_realForceSetStaticFinal = nullptr;

void JNICALL Thunk_ForceSetStaticFinalField(JNIEnv* env, jclass /*natCls*/, jstring fieldName, jobject typeface) {
    if (!g_realForceSetStaticFinal) return;
    jclass tfCls = env->FindClass("android/graphics/Typeface");
    if (!tfCls) {
        env->ExceptionClear();
        return;
    }
    g_realForceSetStaticFinal(env, tfCls, fieldName, typeface);
    env->DeleteLocalRef(tfCls);
}

inline void applyLegacyTypeface(JNIEnv* env, jclass c, jlong paintPtr, jlong tfPtr) {
    if (g_realPaintSetTypeface && tfPtr != 0) {
        g_realPaintSetTypeface(env, c, paintPtr, tfPtr);
    }
}

jlong JNICALL Thunk_FontFamilyBuild4(JNIEnv* env, jobject c, jlong b, jstring lang, jint var, jboolean custom) {
    return g_realFontFamilyBuild ? g_realFontFamilyBuild(env, c, b, lang, var, custom, JNI_FALSE, 0) : 0;
}
jlong JNICALL Thunk_LineBreakerInit4(JNIEnv* env, jclass c, jint bs, jint hs, jboolean just, jintArray ind) {
    return g_realLineBreakerInit ? g_realLineBreakerInit(env, c, bs, hs, just, ind, JNI_FALSE) : 0;
}
void JNICALL Thunk_MtAddStyleRun5(JNIEnv* env, jclass c, jlong m, jlong p, jint s, jint e, jboolean rtl) {
    if (g_realMtAddStyleRun) g_realMtAddStyleRun(env, c, m, p, s, e, rtl, 0, 0, JNI_FALSE);
}
jlong JNICALL Thunk_MtBuild5(JNIEnv* env, jclass c, jlong b, jlong hint, jcharArray txt, jboolean ch, jboolean cl) {
    return g_realMtBuild ? g_realMtBuild(env, c, b, hint, txt, ch, cl, JNI_FALSE, JNI_FALSE) : 0;
}
jfloat JNICALL Thunk_PaintAscent2(JNIEnv* env, jclass c, jlong p, jlong tf) {
    applyLegacyTypeface(env, c, p, tf);
    return g_realPaintAscent ? g_realPaintAscent(env, c, p) : 0.0f;
}
jfloat JNICALL Thunk_PaintDescent2(JNIEnv* env, jclass c, jlong p, jlong tf) {
    applyLegacyTypeface(env, c, p, tf);
    return g_realPaintDescent ? g_realPaintDescent(env, c, p) : 0.0f;
}
jfloat JNICALL Thunk_PaintFontMetrics2(JNIEnv* env, jclass c, jlong p, jobject fm) {
    return g_realPaintFontMetrics ? g_realPaintFontMetrics(env, c, p, fm, JNI_FALSE) : 0.0f;
}
jint JNICALL Thunk_PaintFontMetricsInt2(JNIEnv* env, jclass c, jlong p, jobject fmi) {
    return g_realPaintFontMetricsInt ? g_realPaintFontMetricsInt(env, c, p, fmi, JNI_FALSE) : 0;
}
jint JNICALL Thunk_PaintFontMetricsInt3(JNIEnv* env, jclass c, jlong p, jlong tf, jobject fmi) {
    applyLegacyTypeface(env, c, p, tf);
    return g_realPaintFontMetricsInt ? g_realPaintFontMetricsInt(env, c, p, fmi, JNI_FALSE) : 0;
}
jfloat JNICALL Thunk_PaintTextAdvC(JNIEnv* env, jclass c, jlong p, jlong tf, jcharArray t, jint idx, jint cnt, jint ci, jint cc, jboolean rtl, jfloatArray adv, jint ai) {
    applyLegacyTypeface(env, c, p, tf);
    return g_realPaintTextAdvC ? g_realPaintTextAdvC(env, c, p, t, idx, cnt, ci, cc, rtl, adv, ai) : 0.0f;
}
jfloat JNICALL Thunk_PaintTextAdvS(JNIEnv* env, jclass c, jlong p, jlong tf, jstring t, jint s, jint e, jint cs, jint ce, jboolean rtl, jfloatArray adv, jint ai) {
    applyLegacyTypeface(env, c, p, tf);
    return g_realPaintTextAdvS ? g_realPaintTextAdvS(env, c, p, t, s, e, cs, ce, rtl, adv, ai) : 0.0f;
}
jint JNICALL Thunk_PaintBreakC(JNIEnv* env, jclass c, jlong p, jlong tf, jcharArray t, jint idx, jint cnt, jfloat maxW, jint bForw, jfloatArray mw) {
    applyLegacyTypeface(env, c, p, tf);
    return g_realPaintBreakC ? g_realPaintBreakC(env, c, p, t, idx, cnt, maxW, bForw, mw) : 0;
}
jint JNICALL Thunk_PaintBreakS(JNIEnv* env, jclass c, jlong p, jlong tf, jstring t, jboolean forw, jfloat maxW, jint bForw, jfloatArray mw) {
    applyLegacyTypeface(env, c, p, tf);
    return g_realPaintBreakS ? g_realPaintBreakS(env, c, p, t, forw, maxW, bForw, mw) : 0;
}
void JNICALL Thunk_PaintStrBounds(JNIEnv* env, jclass c, jlong p, jlong tf, jstring t, jint s, jint e, jint bidi, jobject bounds) {
    applyLegacyTypeface(env, c, p, tf);
    if (g_realPaintStrBounds) g_realPaintStrBounds(env, c, p, t, s, e, bidi, bounds);
}
void JNICALL Thunk_PaintCharBounds(JNIEnv* env, jclass c, jlong p, jlong tf, jcharArray t, jint idx, jint cnt, jint bidi, jobject bounds) {
    applyLegacyTypeface(env, c, p, tf);
    if (g_realPaintCharBounds) g_realPaintCharBounds(env, c, p, t, idx, cnt, bidi, bounds);
}
jboolean JNICALL Thunk_PaintHasGlyph(JNIEnv* env, jclass c, jlong p, jlong tf, jint bidi, jstring str) {
    applyLegacyTypeface(env, c, p, tf);
    return g_realPaintHasGlyph ? g_realPaintHasGlyph(env, c, p, bidi, str) : JNI_FALSE;
}
jfloat JNICALL Thunk_PaintRunAdv(JNIEnv* env, jclass c, jlong p, jlong tf, jcharArray t, jint s, jint e, jint cs, jint ce, jboolean rtl, jint off) {
    applyLegacyTypeface(env, c, p, tf);
    return g_realPaintRunAdv ? g_realPaintRunAdv(env, c, p, t, s, e, cs, ce, rtl, off) : 0.0f;
}
jint JNICALL Thunk_PaintOffsetAdv(JNIEnv* env, jclass c, jlong p, jlong tf, jcharArray t, jint s, jint e, jint cs, jint ce, jboolean rtl, jfloat adv) {
    applyLegacyTypeface(env, c, p, tf);
    return g_realPaintOffsetAdv ? g_realPaintOffsetAdv(env, c, p, t, s, e, cs, ce, rtl, adv) : 0;
}
jint JNICALL Thunk_TypefaceWrite2(JNIEnv* env, jclass c, jobject buf, jlongArray ptrs) {
    return g_realTypefaceWrite ? g_realTypefaceWrite(env, c, buf, 0, ptrs) : 0;
}
jlongArray JNICALL Thunk_TypefaceRead1(JNIEnv* env, jclass c, jobject buf) {
    return g_realTypefaceRead ? g_realTypefaceRead(env, c, buf, 0) : nullptr;
}

void JNICALL Thunk_Preload_V(JNIEnv* env, jclass clazz) {
    if (g_realPreload) {
        (void)g_realPreload(env, clazz);
    }
}

void JNICALL Thunk_NoopShadersDiskCache(JNIEnv*, jclass, jstring, jstring) {}

jint JNICALL Thunk_SyncAndDrawFrame(JNIEnv* env, jobject clazz,
                                    jlong proxyPtr, jlongArray frameInfo, jint frameInfoSize) {
    if (!g_realSyncAndDrawFrame) {
        return 0;
    }
    constexpr jint kExpectedSize = 14; // Android 17 UI_THREAD_FRAME_INFO_SIZE
    if (frameInfoSize == kExpectedSize) {
        return g_realSyncAndDrawFrame(env, clazz, proxyPtr, frameInfo, frameInfoSize);
    }
    jlong buf[kExpectedSize] = {0};
    jint toCopy = (frameInfoSize < kExpectedSize) ? frameInfoSize : kExpectedSize;
    if (frameInfo && toCopy > 0) {
        env->GetLongArrayRegion(frameInfo, 0, toCopy, buf);
    }
    jlongArray padded = env->NewLongArray(kExpectedSize);
    if (!padded) {
        return 0;
    }
    env->SetLongArrayRegion(padded, 0, kExpectedSize, buf);
    jint res = g_realSyncAndDrawFrame(env, clazz, proxyPtr, padded, kExpectedSize);
    env->DeleteLocalRef(padded);
    return res;
}

void JNICALL Thunk_SQLiteClose_J(JNIEnv* env, jclass clazz, jlong connectionPtr) {
    if (g_realSQLiteClose) {
        g_realSQLiteClose(env, clazz, connectionPtr, JNI_FALSE);
    }
}

jlong JNICALL Thunk_CreateProxy_ZJ(JNIEnv* env, jobject clazz,
                                   jboolean translucent, jlong rootRenderNodePtr) {
    if (g_realCreateProxy) {
        return g_realCreateProxy(env, clazz, translucent, rootRenderNodePtr, JNI_FALSE);
    }
    return 0;
}

jobject JNICALL Thunk_DecodeBitmap_13(JNIEnv* env, jobject clazz, jlong nativePtr,
                                      jobject jdecoder, jboolean jpostProcess,
                                      jint targetWidth, jint targetHeight, jobject jsubset,
                                      jboolean requireMutable, jint allocator,
                                      jboolean requireUnpremul, jboolean preferRamOverQuality,
                                      jboolean asAlphaMask, jlong colorSpaceHandle,
                                      jboolean extended) {
    if (g_realDecodeBitmap) {
        // allocationLimit = 0 indicates unlimited in ImageDecoder.cpp
        return g_realDecodeBitmap(env, clazz, nativePtr, jdecoder, jpostProcess,
                                  targetWidth, targetHeight, jsubset,
                                  requireMutable, allocator, requireUnpremul,
                                  preferRamOverQuality, asAlphaMask, colorSpaceHandle,
                                  extended, 0LL);
    }
    return nullptr;
}

std::string getClassNameSlash(JNIEnv* env, jclass clazz) {
    if (!clazz || !g_classGetNameMethod) {
        return "<unknown>";
    }
    jstring nameStr = (jstring)g_orig->CallObjectMethod(env, clazz, g_classGetNameMethod);
    if (g_orig->ExceptionCheck(env)) {
        g_orig->ExceptionClear(env);
        return "<unknown>";
    }
    if (!nameStr) {
        return "<unknown>";
    }
    const char* utf = g_orig->GetStringUTFChars(env, nameStr, nullptr);
    std::string res = utf ? utf : "<unknown>";
    if (utf) {
        g_orig->ReleaseStringUTFChars(env, nameStr, utf);
    }
    g_orig->DeleteLocalRef(env, nameStr);
    for (char& ch : res) {
        if (ch == '.') ch = '/';
    }
    return res;
}

jfieldID selectDummyField(const char* sig, bool isStatic) {
    char c = (sig && sig[0]) ? sig[0] : 'I';
    if (isStatic) {
        switch (c) {
            case 'J': return g_dummyStaticLongField;
            case 'Z': return g_dummyStaticBoolField;
            case 'L':
            case '[': return g_dummyStaticObjField;
            default:  return g_dummyStaticIntField;
        }
    } else {
        switch (c) {
            case 'J': return g_dummyLongField;
            case 'F': return g_dummyFloatField;
            case 'D': return g_dummyDoubleField;
            case 'Z': return g_dummyBoolField;
            case 'L':
            case '[': return g_dummyObjField;
            default:  return g_dummyIntField;
        }
    }
}

bool shouldDeferClassOnLegacySdk(const char* name) {
    if (!name || g_sdkInt >= 35) {
        return false;
    }
    // Never intercept JDK internal classes (java/*, sun/*, jdk/*), Robolectric classes, etc.
    // Only defer Android framework classes whose <clinit> would call *Natives before registration.
    if (std::strncmp(name, "android/", 8) != 0) {
        return false;
    }
    if (std::strncmp(name, "android/graphics/Bitmap", 23) == 0 ||
        std::strcmp(name, "android/graphics/Canvas") == 0 ||
        std::strncmp(name, "android/graphics/Rect", 21) == 0 ||
        std::strncmp(name, "android/graphics/Point", 22) == 0 ||
        std::strncmp(name, "android/graphics/Paint$", 23) == 0 ||
        std::strcmp(name, "android/graphics/Matrix") == 0 ||
        std::strcmp(name, "android/graphics/Region") == 0 ||
        std::strcmp(name, "android/graphics/Picture") == 0 ||
        std::strncmp(name, "android/graphics/NinePatch", 26) == 0 ||
        std::strncmp(name, "android/graphics/ImageDecoder", 29) == 0 ||
        std::strcmp(name, "android/graphics/YuvImage") == 0 ||
        std::strcmp(name, "android/graphics/Camera") == 0 ||
        std::strcmp(name, "android/util/Size") == 0 ||
        std::strncmp(name, "android/database/", 17) == 0 ||
        std::strcmp(name, "android/os/SystemProperties") == 0) {
        return false;
    }
    return true;
}

jclass JNICALL Hook_FindClass(JNIEnv* env, const char* name) {
    if (shouldDeferClassOnLegacySdk(name)) {
        g_lastMissingClassName = name;
        return (jclass)g_orig->NewLocalRef(env, g_dummyClass);
    }
    jclass c = g_orig->FindClass(env, name);
    if (c != nullptr) {
        return c;
    }
    g_orig->ExceptionClear(env);
    g_lastMissingClassName = name ? name : "";
    if (g_debug) {
        fprintf(stderr, "[robolectric-arm64] FindClass missing '%s' -> using ShimDummy\n",
                name ? name : "<null>");
    }
    return (jclass)g_orig->NewLocalRef(env, g_dummyClass);
}

jfieldID JNICALL Hook_GetFieldID(JNIEnv* env, jclass clazz, const char* name, const char* sig) {
    if (g_orig->IsSameObject(env, clazz, g_dummyClass)) {
        return selectDummyField(sig, false);
    }
    jfieldID id = g_orig->GetFieldID(env, clazz, name, sig);
    if (id != nullptr) {
        return id;
    }
    g_orig->ExceptionClear(env);
    if (g_debug) {
        std::string cn = getClassNameSlash(env, clazz);
        fprintf(stderr, "[robolectric-arm64] GetFieldID missing %s.%s (%s) -> dummy\n",
                cn.c_str(), name ? name : "", sig ? sig : "");
    }
    return selectDummyField(sig, false);
}

jfieldID JNICALL Hook_GetStaticFieldID(JNIEnv* env, jclass clazz, const char* name, const char* sig) {
    if (g_orig->IsSameObject(env, clazz, g_dummyClass)) {
        return selectDummyField(sig, true);
    }
    jfieldID id = g_orig->GetStaticFieldID(env, clazz, name, sig);
    if (id != nullptr) {
        return id;
    }
    g_orig->ExceptionClear(env);
    if (g_debug) {
        std::string cn = getClassNameSlash(env, clazz);
        fprintf(stderr, "[robolectric-arm64] GetStaticFieldID missing %s.%s (%s) -> dummy\n",
                cn.c_str(), name ? name : "", sig ? sig : "");
    }
    return selectDummyField(sig, true);
}

jmethodID JNICALL Hook_GetMethodID(JNIEnv* env, jclass clazz, const char* name, const char* sig) {
    if (g_orig->IsSameObject(env, clazz, g_dummyClass)) {
        return g_dummyVoidMethod;
    }
    jmethodID id = g_realGetMethodID(env, clazz, name, sig);
    if (id != nullptr) {
        return id;
    }
    g_orig->ExceptionClear(env);
    if (name && sig && std::strcmp(name, "<init>") == 0 &&
        std::strcmp(sig, "(JJIIIZ[BLandroid/graphics/NinePatch$InsetStruct;Z)V") == 0) {
        jmethodID legacy8 = g_realGetMethodID(
            env, clazz, "<init>", "(JIIIZ[BLandroid/graphics/NinePatch$InsetStruct;Z)V");
        if (legacy8 != nullptr) {
            recordAdaptedBitmapCtor(legacy8);
            return legacy8;
        }
        g_orig->ExceptionClear(env);
    }
    if (g_debug) {
        std::string cn = getClassNameSlash(env, clazz);
        fprintf(stderr, "[robolectric-arm64] GetMethodID missing %s.%s%s -> dummy\n",
                cn.c_str(), name ? name : "", sig ? sig : "");
    }
    return g_dummyVoidMethod;
}

jmethodID JNICALL Hook_GetStaticMethodID(JNIEnv* env, jclass clazz, const char* name, const char* sig) {
    if (g_orig->IsSameObject(env, clazz, g_dummyClass)) {
        return g_dummyStaticVoidMethod;
    }
    jmethodID id = g_orig->GetStaticMethodID(env, clazz, name, sig);
    if (id != nullptr) {
        return id;
    }
    g_orig->ExceptionClear(env);
    if (g_debug) {
        std::string cn = getClassNameSlash(env, clazz);
        fprintf(stderr, "[robolectric-arm64] GetStaticMethodID missing %s.%s%s -> dummy\n",
                cn.c_str(), name ? name : "", sig ? sig : "");
    }
    return g_dummyStaticVoidMethod;
}

std::vector<std::string> candidateRoboNativesClasses(const std::string& clsSlash) {
    std::vector<std::string> out;
    if (clsSlash == "android/graphics/ColorSpace$Rgb$Native") {
        out.push_back("org/robolectric/nativeruntime/ColorSpaceRgbNatives");
        return out;
    }
    if (clsSlash == "android/graphics/Matrix$ExtraNatives") {
        out.push_back("org/robolectric/nativeruntime/MatrixNatives");
        return out;
    }
    if (clsSlash == "android/graphics/fonts/FontFamily") {
        out.push_back("org/robolectric/nativeruntime/FontsFontFamilyNatives");
        return out;
    }
    if (clsSlash == "android/graphics/FontFamily") {
        out.push_back("org/robolectric/nativeruntime/FontFamilyNatives");
        return out;
    }

    size_t slash = clsSlash.rfind('/');
    std::string simple = (slash == std::string::npos) ? clsSlash : clsSlash.substr(slash + 1);
    std::string squashed;
    for (char ch : simple) {
        if (ch != '$') squashed.push_back(ch);
    }
    out.push_back("org/robolectric/nativeruntime/" + squashed + "Natives");
    return out;
}

std::string stripRoboBindingName(const char* rawName) {
    if (!rawName) return "";
    std::string s(rawName);
    const std::string prefix = "$$robo$$";
    const std::string suffix = "$nativeBinding";
    if (s.rfind(prefix, 0) == 0 && s.size() > prefix.size() + suffix.size() &&
        s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0) {
        return s.substr(prefix.size(), s.size() - prefix.size() - suffix.size());
    }
    return s;
}

jint JNICALL Hook_RegisterNatives(JNIEnv* env, jclass clazz,
                                  const JNINativeMethod* methods, jint nMethods) {
    if (nMethods <= 0) {
        return 0;
    }
    bool isDummy = (g_orig->IsSameObject(env, clazz, g_dummyClass) == JNI_TRUE);
    if (isDummy && g_sdkInt > 34) {
        return 0;
    }

    std::string clsName = isDummy ? g_lastMissingClassName : getClassNameSlash(env, clazz);
    int okCount = 0;
    int skipCount = 0;

    for (jint i = 0; i < nMethods; i++) {
        std::string plain = stripRoboBindingName(methods[i].name);
        if (clsName == "android/os/SystemProperties" && plain == "native_set" &&
            std::strcmp(methods[i].signature, "(Ljava/lang/String;Ljava/lang/String;)V") == 0) {
            g_realSystemPropSet = reinterpret_cast<FnSystemPropSet>(methods[i].fnPtr);
        }
    }

    for (jint i = 0; g_sdkInt >= 35 && !isDummy && i < nMethods; i++) {
        JNINativeMethod m = methods[i];
        std::string plain = stripRoboBindingName(m.name);
        if (clsName == "android/os/SystemProperties" && plain == "native_set" &&
            std::strcmp(m.signature, "(Ljava/lang/String;Ljava/lang/String;)V") == 0) {
            g_realSystemPropSet = reinterpret_cast<FnSystemPropSet>(m.fnPtr);
        }
        if (clsName == "android/graphics/HardwareRenderer" &&
            plain == "nSyncAndDrawFrame" && std::strcmp(m.signature, "(J[JI)I") == 0) {
            g_realSyncAndDrawFrame = reinterpret_cast<FnSyncAndDrawFrame>(m.fnPtr);
            m.fnPtr = reinterpret_cast<void*>(&Thunk_SyncAndDrawFrame);
        }

        if (g_orig->RegisterNatives(env, clazz, &m, 1) == 0) {
            okCount++;
        } else {
            g_orig->ExceptionClear(env);
            bool adapted = false;
            if (clsName == "android/database/sqlite/SQLiteConnection" &&
                plain == "nativeClose" && std::strcmp(methods[i].signature, "(JZ)V") == 0) {
                g_realSQLiteClose = reinterpret_cast<FnSQLiteClose_JZ>(methods[i].fnPtr);
                JNINativeMethod alt{methods[i].name, const_cast<char*>("(J)V"),
                                    reinterpret_cast<void*>(&Thunk_SQLiteClose_J)};
                if (g_orig->RegisterNatives(env, clazz, &alt, 1) == 0) {
                    okCount++;
                    adapted = true;
                } else {
                    g_orig->ExceptionClear(env);
                }
            } else if (clsName == "android/graphics/HardwareRenderer" &&
                       plain == "nCreateProxy" && std::strcmp(methods[i].signature, "(ZJZ)J") == 0) {
                g_realCreateProxy = reinterpret_cast<FnCreateProxy_ZJZ>(methods[i].fnPtr);
                JNINativeMethod alt{methods[i].name, const_cast<char*>("(ZJ)J"),
                                    reinterpret_cast<void*>(&Thunk_CreateProxy_ZJ)};
                if (g_orig->RegisterNatives(env, clazz, &alt, 1) == 0) {
                    okCount++;
                    adapted = true;
                } else {
                    g_orig->ExceptionClear(env);
                }
            } else if (clsName == "android/graphics/HardwareRenderer" &&
                       plain == "nIsDrawingEnabledForProcess" &&
                       std::strcmp(methods[i].signature, "()Z") == 0) {
                const char* renamed = "$$robo$$nIsDrawingEnabled$nativeBinding";
                JNINativeMethod alt{const_cast<char*>(renamed), const_cast<char*>("()Z"),
                                    methods[i].fnPtr};
                if (g_orig->RegisterNatives(env, clazz, &alt, 1) == 0) {
                    okCount++;
                    adapted = true;
                } else {
                    g_orig->ExceptionClear(env);
                }
            } else if (clsName == "android/graphics/HardwareRenderer" &&
                       plain == "nSetDrawingEnabledForProcess" &&
                       std::strcmp(methods[i].signature, "(Z)V") == 0) {
                const char* renamed = "$$robo$$nSetDrawingEnabled$nativeBinding";
                JNINativeMethod alt{const_cast<char*>(renamed), const_cast<char*>("(Z)V"),
                                    methods[i].fnPtr};
                if (g_orig->RegisterNatives(env, clazz, &alt, 1) == 0) {
                    okCount++;
                    adapted = true;
                } else {
                    g_orig->ExceptionClear(env);
                }
            } else if (clsName == "android/graphics/HardwareRenderer" &&
                       plain == "preload" && std::strcmp(methods[i].signature, "()I") == 0) {
                g_realPreload = reinterpret_cast<FnPreload_I>(methods[i].fnPtr);
                JNINativeMethod alt{methods[i].name, const_cast<char*>("()V"),
                                    reinterpret_cast<void*>(&Thunk_Preload_V)};
                if (g_orig->RegisterNatives(env, clazz, &alt, 1) == 0) {
                    okCount++;
                    adapted = true;
                } else {
                    g_orig->ExceptionClear(env);
                }
            } else if (clsName == "android/graphics/HardwareRenderer" &&
                       plain == "setupPersistentGraphicsCache") {
                const char* renamed = "$$robo$$setupShadersDiskCache$nativeBinding";
                JNINativeMethod alt{
                    const_cast<char*>(renamed),
                    const_cast<char*>("(Ljava/lang/String;Ljava/lang/String;)V"),
                    reinterpret_cast<void*>(&Thunk_NoopShadersDiskCache)};
                if (g_orig->RegisterNatives(env, clazz, &alt, 1) == 0) {
                    okCount++;
                    adapted = true;
                } else {
                    g_orig->ExceptionClear(env);
                }
            } else if (clsName == "android/graphics/ImageDecoder" &&
                       plain == "nDecodeBitmap" &&
                       std::strcmp(methods[i].signature,
                                   "(JLandroid/graphics/ImageDecoder;ZIILandroid/graphics/Rect;ZIZZZJZJ)Landroid/graphics/Bitmap;") == 0) {
                g_realDecodeBitmap = reinterpret_cast<FnDecodeBitmap_14>(methods[i].fnPtr);
                JNINativeMethod alt{
                    methods[i].name,
                    const_cast<char*>("(JLandroid/graphics/ImageDecoder;ZIILandroid/graphics/Rect;ZIZZZJZ)Landroid/graphics/Bitmap;"),
                    reinterpret_cast<void*>(&Thunk_DecodeBitmap_13)};
                if (g_orig->RegisterNatives(env, clazz, &alt, 1) == 0) {
                    okCount++;
                    adapted = true;
                } else {
                    g_orig->ExceptionClear(env);
                }
            }

            if (!adapted) {
                skipCount++;
                if (g_debug) {
                    fprintf(stderr, "[robolectric-arm64] Skipped %s.%s %s\n",
                            clsName.c_str(), methods[i].name, methods[i].signature);
                }
            } else if (g_debug) {
                fprintf(stderr, "[robolectric-arm64] Adapted signature for %s.%s\n",
                        clsName.c_str(), methods[i].name);
            }
        }
    }

    // For SDK <= 34, Robolectric delegates native calls to org.robolectric.nativeruntime.*Natives
    if (g_sdkInt <= 34) {
        std::vector<std::string> targets = candidateRoboNativesClasses(clsName);
        for (const std::string& targetName : targets) {
            jclass natCls = g_orig->FindClass(env, targetName.c_str());
            if (!natCls) {
                g_orig->ExceptionClear(env);
                continue;
            }
            for (jint i = 0; i < nMethods; i++) {
                std::string plainName = stripRoboBindingName(methods[i].name);
                if (targetName == "org/robolectric/nativeruntime/PaintNatives" &&
                    plainName == "nSetTypeface" && std::strcmp(methods[i].signature, "(JJ)V") == 0) {
                    g_realPaintSetTypeface = reinterpret_cast<FnPaintSetTypeface>(methods[i].fnPtr);
                }
                JNINativeMethod nm;
                nm.name = const_cast<char*>(plainName.c_str());
                nm.signature = methods[i].signature;
                nm.fnPtr = methods[i].fnPtr;
                if (plainName == "nSyncAndDrawFrame" && std::strcmp(nm.signature, "(J[JI)I") == 0) {
                    g_realSyncAndDrawFrame = reinterpret_cast<FnSyncAndDrawFrame>(nm.fnPtr);
                    nm.fnPtr = reinterpret_cast<void*>(&Thunk_SyncAndDrawFrame);
                } else if (targetName == "org/robolectric/nativeruntime/TypefaceNatives" &&
                           plainName == "nativeForceSetStaticFinalField" &&
                           std::strcmp(nm.signature, "(Ljava/lang/String;Landroid/graphics/Typeface;)V") == 0) {
                    g_realForceSetStaticFinal = reinterpret_cast<FnForceSetStaticFinalField>(nm.fnPtr);
                    nm.fnPtr = reinterpret_cast<void*>(&Thunk_ForceSetStaticFinalField);
                }

                if (g_orig->RegisterNatives(env, natCls, &nm, 1) == 0) {
                    okCount++;
                } else {
                    g_orig->ExceptionClear(env);
                    auto regAlt = [&](const char* altName, const char* sig, void* fn) {
                        JNINativeMethod alt{const_cast<char*>(altName), const_cast<char*>(sig), fn};
                        if (g_orig->RegisterNatives(env, natCls, &alt, 1) == 0) okCount++;
                        else g_orig->ExceptionClear(env);
                    };

                    if (plainName == "nativeClose" && std::strcmp(nm.signature, "(JZ)V") == 0) {
                        g_realSQLiteClose = reinterpret_cast<FnSQLiteClose_JZ>(nm.fnPtr);
                        regAlt(nm.name, "(J)V", reinterpret_cast<void*>(&Thunk_SQLiteClose_J));
                    } else if (plainName == "nCreateProxy" && std::strcmp(nm.signature, "(ZJZ)J") == 0) {
                        g_realCreateProxy = reinterpret_cast<FnCreateProxy_ZJZ>(nm.fnPtr);
                        regAlt(nm.name, "(ZJ)J", reinterpret_cast<void*>(&Thunk_CreateProxy_ZJ));
                    } else if (plainName == "nIsDrawingEnabledForProcess" && std::strcmp(nm.signature, "()Z") == 0) {
                        regAlt("nIsDrawingEnabled", "()Z", nm.fnPtr);
                    } else if (plainName == "nSetDrawingEnabledForProcess" && std::strcmp(nm.signature, "(Z)V") == 0) {
                        regAlt("nSetDrawingEnabled", "(Z)V", nm.fnPtr);
                    } else if (plainName == "preload" && std::strcmp(nm.signature, "()I") == 0) {
                        g_realPreload = reinterpret_cast<FnPreload_I>(nm.fnPtr);
                        regAlt(nm.name, "()V", reinterpret_cast<void*>(&Thunk_Preload_V));
                    } else if (plainName == "setupPersistentGraphicsCache") {
                        regAlt("setupShadersDiskCache", "(Ljava/lang/String;Ljava/lang/String;)V",
                               reinterpret_cast<void*>(&Thunk_NoopShadersDiskCache));
                    } else if (plainName == "nDecodeBitmap" &&
                               std::strcmp(nm.signature,
                                           "(JLandroid/graphics/ImageDecoder;ZIILandroid/graphics/Rect;ZIZZZJZJ)Landroid/graphics/Bitmap;") == 0) {
                        g_realDecodeBitmap = reinterpret_cast<FnDecodeBitmap_14>(nm.fnPtr);
                        regAlt(nm.name,
                               "(JLandroid/graphics/ImageDecoder;ZIILandroid/graphics/Rect;ZIZZZJZ)Landroid/graphics/Bitmap;",
                               reinterpret_cast<void*>(&Thunk_DecodeBitmap_13));
                    } else if (plainName == "nBuild" &&
                               std::strcmp(nm.signature, "(JLjava/lang/String;IZZI)J") == 0) {
                        g_realFontFamilyBuild = reinterpret_cast<FnFontFamilyBuild6>(nm.fnPtr);
                        regAlt(nm.name, "(JLjava/lang/String;IZ)J", reinterpret_cast<void*>(&Thunk_FontFamilyBuild4));
                    } else if (plainName == "nInit" &&
                               std::strcmp(nm.signature, "(IIZ[IZ)J") == 0) {
                        g_realLineBreakerInit = reinterpret_cast<FnLineBreakerInit5>(nm.fnPtr);
                        regAlt(nm.name, "(IIZ[I)J", reinterpret_cast<void*>(&Thunk_LineBreakerInit4));
                    } else if (plainName == "nAddStyleRun" &&
                               std::strcmp(nm.signature, "(JJIIZIIZ)V") == 0) {
                        g_realMtAddStyleRun = reinterpret_cast<FnMtAddStyleRun8>(nm.fnPtr);
                        regAlt(nm.name, "(JJIIZ)V", reinterpret_cast<void*>(&Thunk_MtAddStyleRun5));
                    } else if (plainName == "nBuildMeasuredText" &&
                               std::strcmp(nm.signature, "(JJ[CZZZZ)J") == 0) {
                        g_realMtBuild = reinterpret_cast<FnMtBuild6>(nm.fnPtr);
                        regAlt(nm.name, "(JJ[CZZ)J", reinterpret_cast<void*>(&Thunk_MtBuild5));
                    } else if (plainName == "nativeWriteTypefaces" &&
                               std::strcmp(nm.signature, "(Ljava/nio/ByteBuffer;I[J)I") == 0) {
                        g_realTypefaceWrite = reinterpret_cast<FnTypefaceWrite>(nm.fnPtr);
                        regAlt(nm.name, "(Ljava/nio/ByteBuffer;[J)I", reinterpret_cast<void*>(&Thunk_TypefaceWrite2));
                    } else if (plainName == "nativeReadTypefaces" &&
                               std::strcmp(nm.signature, "(Ljava/nio/ByteBuffer;I)[J") == 0) {
                        g_realTypefaceRead = reinterpret_cast<FnTypefaceRead>(nm.fnPtr);
                        regAlt(nm.name, "(Ljava/nio/ByteBuffer;)[J", reinterpret_cast<void*>(&Thunk_TypefaceRead1));
                    } else if (targetName == "org/robolectric/nativeruntime/PaintNatives") {
                        if (plainName == "nAscent" && std::strcmp(nm.signature, "(J)F") == 0) {
                            g_realPaintAscent = reinterpret_cast<FnPaintAscent>(nm.fnPtr);
                            regAlt(nm.name, "(JJ)F", reinterpret_cast<void*>(&Thunk_PaintAscent2));
                        } else if (plainName == "nDescent" && std::strcmp(nm.signature, "(J)F") == 0) {
                            g_realPaintDescent = reinterpret_cast<FnPaintAscent>(nm.fnPtr);
                            regAlt(nm.name, "(JJ)F", reinterpret_cast<void*>(&Thunk_PaintDescent2));
                        } else if (plainName == "nGetFontMetrics" &&
                                   std::strcmp(nm.signature, "(JLandroid/graphics/Paint$FontMetrics;Z)F") == 0) {
                            g_realPaintFontMetrics = reinterpret_cast<FnPaintFontMetrics>(nm.fnPtr);
                            regAlt(nm.name, "(JLandroid/graphics/Paint$FontMetrics;)F", reinterpret_cast<void*>(&Thunk_PaintFontMetrics2));
                        } else if (plainName == "nGetFontMetricsInt" &&
                                   std::strcmp(nm.signature, "(JLandroid/graphics/Paint$FontMetricsInt;Z)I") == 0) {
                            g_realPaintFontMetricsInt = reinterpret_cast<FnPaintFontMetricsInt>(nm.fnPtr);
                            regAlt(nm.name, "(JLandroid/graphics/Paint$FontMetricsInt;)I", reinterpret_cast<void*>(&Thunk_PaintFontMetricsInt2));
                            regAlt(nm.name, "(JJLandroid/graphics/Paint$FontMetricsInt;)I", reinterpret_cast<void*>(&Thunk_PaintFontMetricsInt3));
                        } else if (plainName == "nGetTextAdvances" &&
                                   std::strcmp(nm.signature, "(J[CIIIII[FI)F") == 0) {
                            g_realPaintTextAdvC = reinterpret_cast<FnPaintTextAdvC>(nm.fnPtr);
                            regAlt(nm.name, "(JJ[CIIIII[FI)F", reinterpret_cast<void*>(&Thunk_PaintTextAdvC));
                        } else if (plainName == "nGetTextAdvances" &&
                                   std::strcmp(nm.signature, "(JLjava/lang/String;IIIII[FI)F") == 0) {
                            g_realPaintTextAdvS = reinterpret_cast<FnPaintTextAdvS>(nm.fnPtr);
                            regAlt(nm.name, "(JJLjava/lang/String;IIIII[FI)F", reinterpret_cast<void*>(&Thunk_PaintTextAdvS));
                        } else if (plainName == "nBreakText" &&
                                   std::strcmp(nm.signature, "(J[CIIFI[F)I") == 0) {
                            g_realPaintBreakC = reinterpret_cast<FnPaintBreakC>(nm.fnPtr);
                            regAlt(nm.name, "(JJ[CIIFI[F)I", reinterpret_cast<void*>(&Thunk_PaintBreakC));
                        } else if (plainName == "nBreakText" &&
                                   std::strcmp(nm.signature, "(JLjava/lang/String;ZFI[F)I") == 0) {
                            g_realPaintBreakS = reinterpret_cast<FnPaintBreakS>(nm.fnPtr);
                            regAlt(nm.name, "(JJLjava/lang/String;ZFI[F)I", reinterpret_cast<void*>(&Thunk_PaintBreakS));
                        } else if (plainName == "nGetStringBounds" &&
                                   std::strcmp(nm.signature, "(JLjava/lang/String;IIILandroid/graphics/Rect;)V") == 0) {
                            g_realPaintStrBounds = reinterpret_cast<FnPaintStrBounds>(nm.fnPtr);
                            regAlt(nm.name, "(JJLjava/lang/String;IIILandroid/graphics/Rect;)V", reinterpret_cast<void*>(&Thunk_PaintStrBounds));
                        } else if (plainName == "nGetCharArrayBounds" &&
                                   std::strcmp(nm.signature, "(J[CIIILandroid/graphics/Rect;)V") == 0) {
                            g_realPaintCharBounds = reinterpret_cast<FnPaintCharBounds>(nm.fnPtr);
                            regAlt(nm.name, "(JJ[CIIILandroid/graphics/Rect;)V", reinterpret_cast<void*>(&Thunk_PaintCharBounds));
                        } else if (plainName == "nHasGlyph" &&
                                   std::strcmp(nm.signature, "(JILjava/lang/String;)Z") == 0) {
                            g_realPaintHasGlyph = reinterpret_cast<FnPaintHasGlyph>(nm.fnPtr);
                            regAlt(nm.name, "(JJILjava/lang/String;)Z", reinterpret_cast<void*>(&Thunk_PaintHasGlyph));
                        } else if (plainName == "nGetRunAdvance" &&
                                   std::strcmp(nm.signature, "(J[CIIIIZI)F") == 0) {
                            g_realPaintRunAdv = reinterpret_cast<FnPaintRunAdv>(nm.fnPtr);
                            regAlt(nm.name, "(JJ[CIIIIZI)F", reinterpret_cast<void*>(&Thunk_PaintRunAdv));
                        } else if (plainName == "nGetOffsetForAdvance" &&
                                   std::strcmp(nm.signature, "(J[CIIIIZF)I") == 0) {
                            g_realPaintOffsetAdv = reinterpret_cast<FnPaintOffsetAdv>(nm.fnPtr);
                            regAlt(nm.name, "(JJ[CIIIIZF)I", reinterpret_cast<void*>(&Thunk_PaintOffsetAdv));
                        }
                    }
                }
            }
            g_orig->DeleteLocalRef(env, natCls);
        }
    }

    if (g_debug) {
        fprintf(stderr, "[robolectric-arm64] Registered %s: %d bound, %d skipped\n",
                clsName.c_str(), okCount, skipCount);
    }
    return 0;
}

struct EnvTableRestoreGuard {
    JNIEnv* env;
    const JniFnTable* orig;
    ~EnvTableRestoreGuard() {
        if (env && orig) {
            env->functions = orig;
        }
    }
};

} // namespace

extern "C" JNIEXPORT jint JNICALL
Java_org_robolectric_nativeruntime_WindowsArm64NativeRuntimeLoader_nativeLoadHostRuntime(
        JNIEnv* env, jclass /*callerCls*/, jstring dllPathJStr, jstring hyphenDirJStr,
        jclass dummyCls, jint sdkInt, jboolean debugLog) {
    std::lock_guard<std::mutex> lock(g_shimMutex);

    if (!dllPathJStr || !dummyCls) {
        return -1;
    }

    const jchar* chars = env->GetStringChars(dllPathJStr, nullptr);
    jsize len = env->GetStringLength(dllPathJStr);
    std::wstring dllPath(reinterpret_cast<const wchar_t*>(chars), static_cast<size_t>(len));
    env->ReleaseStringChars(dllPathJStr, chars);

    HMODULE hMod = LoadLibraryExW(dllPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!hMod) {
        DWORD err = GetLastError();
        fprintf(stderr, "[robolectric-arm64] LoadLibraryExW failed (win32 error=%lu)\n", err);
        return -2;
    }

    using JNI_OnLoad_t = jint(JNICALL*)(JavaVM*, void*);
    auto fnOnLoad = reinterpret_cast<JNI_OnLoad_t>(GetProcAddress(hMod, "JNI_OnLoad"));
    if (!fnOnLoad) {
        fprintf(stderr, "[robolectric-arm64] GetProcAddress(JNI_OnLoad) failed\n");
        return -3;
    }

    JavaVM* vm = nullptr;
    if (env->GetJavaVM(&vm) != JNI_OK || !vm) {
        return -4;
    }

    const JniFnTable* origFunctions = env->functions;
    ensurePersistentRuntimeHooks(const_cast<JniFnTable*>(origFunctions));

    JniFnTable unhookedOrig = *origFunctions;
    unhookedOrig.GetMethodID = g_realGetMethodID ? g_realGetMethodID : origFunctions->GetMethodID;
    unhookedOrig.NewObjectV = g_realNewObjectV ? g_realNewObjectV : origFunctions->NewObjectV;
    g_orig = &unhookedOrig;

    g_dummyClass = dummyCls;
    g_sdkInt = sdkInt;
    g_debug = (debugLog == JNI_TRUE);

    jclass jlClass = unhookedOrig.FindClass(env, "java/lang/Class");
    g_classGetNameMethod = unhookedOrig.GetMethodID(env, jlClass, "getName", "()Ljava/lang/String;");
    unhookedOrig.DeleteLocalRef(env, jlClass);

    g_dummyLongField = unhookedOrig.GetFieldID(env, dummyCls, "dummyLongField", "J");
    g_dummyIntField = unhookedOrig.GetFieldID(env, dummyCls, "dummyIntField", "I");
    g_dummyFloatField = unhookedOrig.GetFieldID(env, dummyCls, "dummyFloatField", "F");
    g_dummyDoubleField = unhookedOrig.GetFieldID(env, dummyCls, "dummyDoubleField", "D");
    g_dummyBoolField = unhookedOrig.GetFieldID(env, dummyCls, "dummyBoolField", "Z");
    g_dummyObjField = unhookedOrig.GetFieldID(env, dummyCls, "dummyObjField", "Ljava/lang/Object;");

    g_dummyStaticLongField = unhookedOrig.GetStaticFieldID(env, dummyCls, "dummyStaticLongField", "J");
    g_dummyStaticIntField = unhookedOrig.GetStaticFieldID(env, dummyCls, "dummyStaticIntField", "I");
    g_dummyStaticBoolField = unhookedOrig.GetStaticFieldID(env, dummyCls, "dummyStaticBoolField", "Z");
    g_dummyStaticObjField = unhookedOrig.GetStaticFieldID(env, dummyCls, "dummyStaticObjField", "Ljava/lang/Object;");

    g_dummyVoidMethod = unhookedOrig.GetMethodID(env, dummyCls, "dummyMethod", "()V");
    g_dummyStaticVoidMethod = unhookedOrig.GetStaticMethodID(env, dummyCls, "dummyStaticMethod", "()V");

    JniFnTable patchedTable = *origFunctions;
    patchedTable.FindClass = Hook_FindClass;
    patchedTable.GetFieldID = Hook_GetFieldID;
    patchedTable.GetStaticFieldID = Hook_GetStaticFieldID;
    patchedTable.GetMethodID = Hook_GetMethodID;
    patchedTable.GetStaticMethodID = Hook_GetStaticMethodID;
    patchedTable.RegisterNatives = Hook_RegisterNatives;

    EnvTableRestoreGuard restore{env, origFunctions};
    env->functions = &patchedTable;

    jint rc = fnOnLoad(vm, nullptr);

    env->functions = origFunctions;
    restore.env = nullptr;
    g_orig = nullptr;

    if (origFunctions->ExceptionCheck(env)) {
        if (g_debug) {
            origFunctions->ExceptionDescribe(env);
        }
        origFunctions->ExceptionClear(env);
    }

    if (rc >= 0 && g_realSystemPropSet && hyphenDirJStr) {
        jstring keyJStr = env->NewStringUTF("ro.hyphen.data.dir");
        if (keyJStr) {
            g_realSystemPropSet(env, dummyCls, keyJStr, hyphenDirJStr);
            if (env->ExceptionCheck()) {
                env->ExceptionClear();
            }
            env->DeleteLocalRef(keyJStr);
        }
    }

    return rc;
}
