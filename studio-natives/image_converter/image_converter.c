// image_converter.dll for Android Studio on Windows ARM64.
//
// Native half of com.android.emulator.ImageConverter, which Studio uses to turn the emulator's
// packed RGB888 frames into ARGB ints for the Running Devices panel. Google ships it for x64 only;
// without it Studio falls back to unpackRgb888Slow, a Java loop that reads every byte through
// ByteString.byteAt(). Behaviour matches unpackRgb888Slow: each 3-byte R,G,B triple becomes
// 0xFF000000 | R << 16 | G << 8 | B.
//
//   private static native void initNative();
//   private static native void unpackRgb888(byte[] bytes, int offset, int length, int[] pixels);
#include <jni.h>
#include <stdint.h>
#include <stddef.h>
#if defined(__aarch64__) || defined(_M_ARM64)
#include <arm_neon.h>
#endif

// Converts n pixels. Little-endian ARGB ints are B,G,R,A in memory.
void rgb888_to_argb(const uint8_t *src, uint32_t *dst, size_t n) {
    size_t i = 0;
#if defined(__aarch64__) || defined(_M_ARM64)
    const uint8x16_t alpha = vdupq_n_u8(0xFF);
    for (; i + 16 <= n; i += 16) {
        uint8x16x3_t rgb = vld3q_u8(src + 3 * i);
        uint8x16x4_t bgra = {{rgb.val[2], rgb.val[1], rgb.val[0], alpha}};
        vst4q_u8((uint8_t *)(dst + i), bgra);
    }
#endif
    for (; i < n; i++) {
        const uint8_t *p = src + 3 * i;
        dst[i] = 0xFF000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
    }
}

static void throw_iae(JNIEnv *env, const char *message) {
    jclass c = (*env)->FindClass(env, "java/lang/IllegalArgumentException");
    if (c) (*env)->ThrowNew(env, c, message);
}

JNIEXPORT void JNICALL Java_com_android_emulator_ImageConverter_initNative(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;  // nothing to set up: NEON is part of the ARM64 baseline
}

JNIEXPORT void JNICALL Java_com_android_emulator_ImageConverter_unpackRgb888(
        JNIEnv *env, jclass cls, jbyteArray bytes, jint offset, jint length, jintArray pixels) {
    (void)cls;
    if (length <= 0) return;
    if (bytes == NULL || pixels == NULL) { throw_iae(env, "null array"); return; }
    jsize nbytes = (*env)->GetArrayLength(env, bytes);
    jsize npixels = (*env)->GetArrayLength(env, pixels);
    size_t n = (size_t)length / 3;
    if (offset < 0 || (size_t)offset + (size_t)length > (size_t)nbytes || n > (size_t)npixels) {
        throw_iae(env, "image does not fit the arrays");
        return;
    }
    uint8_t *src = (*env)->GetPrimitiveArrayCritical(env, bytes, NULL);
    if (src == NULL) return;
    uint32_t *dst = (*env)->GetPrimitiveArrayCritical(env, pixels, NULL);
    if (dst != NULL) {
        rgb888_to_argb(src + offset, dst, n);
        (*env)->ReleasePrimitiveArrayCritical(env, pixels, dst, 0);
    }
    (*env)->ReleasePrimitiveArrayCritical(env, bytes, src, JNI_ABORT);
}
