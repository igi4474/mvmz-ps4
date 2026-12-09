Khronos API headers, unmodified, used for the PC build (the PS4 toolchain ships its own copy).

- GLES2/*.h: https://github.com/KhronosGroup/OpenGL-Registry commit 6af574a14089ccfee87efe230ebcdd8742859813 (api/GLES2)
- EGL/*.h, KHR/khrplatform.h: https://github.com/KhronosGroup/EGL-Registry commit aa39a34729e6d20b0b982e279c351976a5c91075 (api/)

Licences (SPDX line in each file): GLES2/gl2.h and gl2ext.h MIT; GLES2/gl2platform.h and EGL/*.h
Apache-2.0 (GPL-3.0 compatible); KHR/khrplatform.h has its own MIT-style permission notice.
The compiled program only uses declarations from them.
