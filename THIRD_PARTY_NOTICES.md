# Third-party notices

mvmz-ps4 is licensed under GPL-3.0-or-later (see `LICENSE`). It uses or will use the components
below. Each keeps its own licence; licence texts ship with their sources (`third_party/`) and with
release packages. "Status" says whether a component is already part of the build or still planned.

| component | upstream | licence | used for | status |
|---|---|---|---|---|
| QuickJS-ng | https://github.com/quickjs-ng/quickjs | MIT | JavaScript engine, kept as a build option for comparison (`-DMVMZ_JS_ENGINE=ng`) | Phase 1 |
| QuickJS (Fabrice Bellard), release 2026-06-04 | https://bellard.org/quickjs/ | MIT | JavaScript engine, default (`third_party/quickjs-bellard`, unmodified; our changes in `patches/quickjs-bellard`) | Phase 2 |
| Khronos EGL/GLES2 headers | https://github.com/KhronosGroup/EGL-Registry, https://github.com/KhronosGroup/OpenGL-Registry | MIT (gl2.h, gl2ext.h), Apache-2.0 (EGL headers, gl2platform.h), MIT-style (khrplatform.h) | GL declarations for the PC build (`third_party/khronos`, pinned commits in its README) | Phase 1 |
| SDL2 (PacBrew PS4 port) | https://github.com/libsdl-org/SDL, PacBrew ps4 port | zlib | window, GLES2 context, audio, game controller | Phase 1 (PS4) |
| pixman 0.42.2 | https://gitlab.freedesktop.org/pixman/pixman | MIT | Canvas 2D compositing (sources fetched by `scripts/fetch-deps.sh` at a pinned commit, built by `cmake/deps.cmake`) | Phase 3 |
| FreeType 2.13.3 | https://freetype.org | FreeType License (FTL), chosen from its FTL/GPLv2 dual licence; includes its zlib copy (zlib licence) for WOFF | glyph loading, rasterising, stroking (fetched and built like pixman) | Phase 3 |
| HarfBuzz | https://github.com/harfbuzz/harfbuzz | MIT ("Old MIT") | text shaping, only if needed | optional |
| stb_image, stb_image_write | https://github.com/nothings/stb | MIT or public domain (Unlicense), chosen: MIT | PNG/JPEG decoding and PNG screenshots in the Phase 1 spike (`third_party/stb`, pinned commit in its README) | Phase 1 |
| libpng | http://www.libpng.org/pub/png/libpng.html | libpng License (PNG Reference Library License v2) | PNG decoding | planned (Phase 2) |
| zlib | https://zlib.net | zlib | PNG, WOFF fonts | planned (Phase 2) |
| libjpeg-turbo | https://libjpeg-turbo.org | IJG License + BSD-3-Clause + zlib | JPEG decoding | planned |
| libogg 1.3.5, libvorbis 1.3.7 | https://xiph.org | BSD-3-Clause | Ogg Vorbis decoding (fetched and built like pixman) | Phase 3 |
| mimalloc 3.7.2 (commit d152301e379f) | https://github.com/microsoft/mimalloc | MIT (`LICENSE`, Copyright (c) 2018-2025 Microsoft Corporation, Daan Leijen) | the PS4 program's only allocator (malloc, free and the rest, for our code, the libc, SDL, QuickJS and JSC; `docs/JSC-STUDY.md` §13); fetched at the pinned commit by `scripts/fetch-deps.sh`, our changes in `patches/mimalloc` (PS4 port of its Unix layer) | PS4 |
| Effekseer (EffekseerForNative, GL renderer) | https://github.com/effekseer/Effekseer | MIT | native replacement for MZ's effekseer.wasm | planned (Phase 5) |
| WAMR (WebAssembly Micro Runtime) | https://github.com/bytecodealliance/wasm-micro-runtime | Apache-2.0 WITH LLVM-exception | WebAssembly fallback, only if a game needs it | optional |
| Inter 4.1 | https://github.com/rsms/inter | SIL Open Font License 1.1 (`assets/fonts/LICENSE-Inter.txt`) | UI font of the picker and menu (`assets/fonts`, unmodified; shipped in the package's `fonts/`) | Phase 4 |
| WenQuanYi Micro Hei | http://wenq.org | Apache-2.0 or GPL-3.0 (with font exception), chosen: Apache-2.0 | CJK fallback for game titles in the picker and menu; not in this repository, copied into the package from the mkxp-z checkout, as mkxp-z-ps4 ships it | Phase 4 |
| Noto Sans CJK | https://github.com/notofonts/noto-cjk | SIL Open Font License 1.1 | fallback font for CJK text drawn by games | planned |
| DejaVu Sans Mono 2.37 | https://dejavu-fonts.github.io | Bitstream Vera Fonts licence (DejaVu changes public domain), text in `tests/api/fixture/fonts/LICENSE-DejaVu.txt` | test font for the font and Canvas 2D tests only (`tests/api/fixture/fonts`, unmodified); not shipped in packages | tests |
| libwebm, libvpx | https://chromium.googlesource.com/webm | BSD-3-Clause | WebM video (after the alpha) | optional |
| JavaScriptCore (WebKit, tag webkitgtk-2.54.4, JSCOnly port) | https://github.com/WebKit/WebKit | BSD-2-Clause (most files) and LGPL-2.0/2.1-or-later (`Source/JavaScriptCore/COPYING.LIB`; used under GPL-3.0 as those terms allow); `runtime/JSDateMath.*` MPL-1.1/GPL-2.0-or-later/LGPL-2.1-or-later, LGPL/GPL chosen | JavaScript engine with JIT (`docs/JSC-STUDY.md` §11, §14): fetched at the pinned commit by `scripts/fetch-deps.sh --jsc`, our changes in `patches/webkit`, built by `scripts/build-jsc.sh`; in the PS4 app next to QuickJS (used where the JIT works) | PS4 app |
| WTF and bmalloc (WebKit, same tag) | https://github.com/WebKit/WebKit | BSD-2-Clause (most files), LGPL-2.0-or-later (some WTF files, e.g. `text/Base64.cpp`), `wtf/DateMath.*` as JSDateMath; bundled parts: fast_float (Apache-2.0, MIT or BSL-1.0; MIT chosen), simdutf (MIT, `LICENSE-simdutf.txt`), Int128 and SequenceLocked (Apache-2.0, from Abseil), dragonbox (Apache-2.0 WITH LLVM-exception or BSL-1.0, `LICENSE-dragonbox.txt`), libc++ and LLVM pieces (Apache-2.0 WITH LLVM-exception), SIMDe (MIT); `bmalloc/valgrind.h` BSD-style | JSC's support libraries, built with it | PS4 app |
| ICU 4C | https://github.com/unicode-org/icu | Unicode License (ICU 58+ notice; Unicode-3.0 from ICU 74); WebKit bundles ICU headers under the same notice (`Source/WTF/icu/LICENSE`) | Unicode data and collation for JSC (release 78.3, archives fetched and SHA-512 checked by `scripts/fetch-deps.sh --jsc`, data trimmed by `cmake/jsc/icu-filter.json`) | PS4 app |
| libc++, libc++abi and libunwind 18 (LLVM, tag llvmorg-18.1.3) | https://github.com/llvm/llvm-project | Apache-2.0 WITH LLVM-exception | C++ standard library and unwinder for JSC on the PS4 (OpenOrbis' libc++ is 12; WebKit needs C++23), static; fetched by `scripts/fetch-deps.sh --jsc`, our changes in `patches/libcxx` | PS4 app |

Code reused from related projects (origin noted in the commit that adds it):

| project | licence | reused for |
|---|---|---|
| mkxp-z (https://github.com/mkxp-z/mkxp-z) | GPL-2.0-or-later | PS4 platform code ideas, scaling, shader handling |
| mkxp-z-ps4 (igi4474) | GPL-2.0-or-later (as mkxp-z) | PS4 musl/libkernel compatibility layer (`compat/`), picker, touchpad menu, packaging, bytecode cache design |
| easyrpg-ps4 (igi4474) | GPL-3.0 | toolchain and dependency build scripts, packaging tools |

Build and development tools (not shipped in packages): OpenOrbis PS4 toolchain, PacBrew, LLVM/Clang,
Node.js (MIT) and Playwright (Apache-2.0) for the API tracer and differential tests, Chromium
(BSD-3-Clause and others) as the reference browser.

Not part of this repository, ever: Sony SDK files, firmware modules (including the two shader
compiler modules users supply themselves), game files, RPG Maker RTP/assets, and fonts without a
redistributable licence. RPG Maker MV/MZ games bring their own copies of pixi.js, Effekseer for
WebGL, localforage, pako and other libraries; the runtime loads them from the game folder.
