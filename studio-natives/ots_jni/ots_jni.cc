// ots_jni.dll for Android Studio on Windows ARM64.
//
// Native half of com.android.tools.idea.fonts.FontSanitizer, which Studio runs every font file
// through (OpenType Sanitizer) before handing it to java.awt.Font. Google ships it for x64 only;
// without it FontSanitizer throws FontSanitizerUnavailableException and fonts cannot be previewed.
//
//   private static native byte[] nSanitize(byte[] fontBytes);
//
// Returns the sanitized font (WOFF and WOFF2 come back as plain OpenType), or null when OTS rejects
// the font, which FontSanitizer reports as InvalidFontException. FontSanitizer has already
// rejected empty input and input over 32 MiB.
#include <jni.h>
#include <stdint.h>
#include <new>
#include <vector>

#include "opentype-sanitiser.h"
#include "ots-memory-stream.h"

namespace {
// Output can be larger than the input (WOFF2 is decompressed); cap it well above any real font.
const size_t kMaxOutput = 256u << 20;

jbyteArray Sanitize(JNIEnv *env, jbyteArray font) {
    if (font == nullptr) return nullptr;
    jsize n = env->GetArrayLength(font);
    if (n <= 0) return nullptr;
    std::vector<uint8_t> in(static_cast<size_t>(n));
    env->GetByteArrayRegion(font, 0, n, reinterpret_cast<jbyte *>(in.data()));
    if (env->ExceptionCheck()) return nullptr;

    ots::ExpandingMemoryStream out(in.size() + 4096, kMaxOutput);
    ots::OTSContext context;  // default table actions and no messages, as OTS's own tools
    if (!context.Process(&out, in.data(), in.size())) return nullptr;

    jsize m = static_cast<jsize>(out.Tell());
    jbyteArray result = env->NewByteArray(m);
    if (result != nullptr)
        env->SetByteArrayRegion(result, 0, m, static_cast<const jbyte *>(out.get()));
    return result;
}
}  // namespace

extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_android_tools_idea_fonts_FontSanitizer_nSanitize(JNIEnv *env, jclass, jbyteArray font) {
    try {
        return Sanitize(env, font);
    } catch (const std::bad_alloc &) {
        return nullptr;  // too large to sanitize: treat as rejected
    }
}
