// Force-included before VideoDecoderWin.cc (see ../build.sh), which is compiled unchanged.
//
// Google builds video_decoder.dll with MinGW GCC, and the source's __MINGW32__ block defines
// std::__throw_bad_array_new_length() to avoid libstdc++. llvm-mingw uses libc++, where that function
// is already an inline definition in <new>. Include the C++ headers the source uses first, then rename
// the source's copy so it becomes an unused function instead of a redefinition. Both versions abort.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>
#define __throw_bad_array_new_length video_decoder_unused_throw_bad_array_new_length
