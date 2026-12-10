# QuickJS (Fabrice Bellard), release 2026-06-04

The default JavaScript engine of mvmz-ps4 (user decision 2026-12-10; quickjs-ng in
`third_party/quickjs` stays available with `-DMVMZ_JS_ENGINE=ng`).

- Source: https://bellard.org/quickjs/quickjs-2026-06-04.tar.xz
  (sha256 `b376e839b322978313d929fd20663b11ba58b75df5a46c126dd19ea2fa70ad2a`)
- Licence: MIT (`LICENSE`).
- Only the engine files are kept (no qjs/qjsc front ends, tests, examples or build files). They are
  unmodified: the build copies `quickjs.c`/`quickjs.h` into the build tree and applies
  `patches/quickjs-bellard/*.patch` there.
