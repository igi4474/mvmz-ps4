# API inventory: what RPG Maker MV/MZ games actually use

Generated 2026-12-09 by `tracer/report.mjs` from 8 traced run(s) of 4 game(s) in headless Chromium (Chromium 159.0.8154.6 Safari/537.36),
plus a static scan of each game folder. **Measured, not guessed:** every entry below was called/read at least once
by game, engine or library code (calls made only by the test harness are filtered out).

How to read an entry: `- [ ] Interface.member` — **n** calls in total — games that used it (`all`, or codenames; `game/mode` when only one mode did) — top argument signatures —
who called it directly (`core` = rpg_*/rmmz_* scripts, `pixi(...)`, `lib:x`, `plugin:x`) and `via` = first non-library
frame further up the stack. `[get]`/`[set]` are attribute reads/writes; `new X` is a constructor call;
`global X [get]` means code referenced the global name `X`. The checkboxes are our implementation checklist.

## Test runs

| codename | game | mode | engine | PIXI | plugins on | minutes | phases reached | page errors |
|---|---|---|---|---|---|---|---|---|
| mv-chasm | Escaped Chasm (MV 1.6.1, encrypted) | browser | MV 1.6.1 | 4.5.4 | 8/8 | 5 | misc, map-idle | 2 |
| mv-chasm | Escaped Chasm (MV 1.6.1, encrypted) | nwjs | MV 1.6.1 | 4.5.4 | 8/8 | 5 | boot, title, map-keyboard, map-gamepad, menu-keyboard, mouse-touch, effects, audio, scenes, save-load, battle, video, misc, map-idle | 1 |
| mv-chasm2 | Escaped Chasm 2 (MV 1.6.1) | browser | MV 1.6.1 | 4.5.4 | 7/8 | 5 | misc, map-idle | 1 |
| mv-chasm2 | Escaped Chasm 2 (MV 1.6.1) | nwjs | MV 1.6.1 | 4.5.4 | 7/8 | 5 | boot, title, map-keyboard, map-gamepad, menu-keyboard, mouse-touch, effects, audio, scenes, save-load, battle, misc, map-idle | 0 |
| mv-yep | MV 1.6.1 + 38 Yanfly free plugins (local test project) | browser | MV 1.6.1 | 4.5.4 | 38/38 | 5 | boot, title, map-keyboard, map-gamepad, menu-keyboard, mouse-touch, effects, audio, scenes, save-load, battle, misc, map-idle | 0 |
| mv-yep | MV 1.6.1 + 38 Yanfly free plugins (local test project) | nwjs | MV 1.6.1 | 4.5.4 | 38/38 | 5 | boot, title, map-keyboard, map-gamepad, menu-keyboard, mouse-touch, effects, audio, scenes, save-load, battle, misc, map-idle | 0 |
| mz-visu | VisuStella MZ sample (MZ 1.9.0) | browser | MZ 1.9.0 | 5.3.12 | 10/13 | 5 | boot, title, map-keyboard, map-gamepad, menu-keyboard, mouse-touch, effects, audio, scenes, save-load, battle, misc, map-idle | 0 |
| mz-visu | VisuStella MZ sample (MZ 1.9.0) | nwjs | MZ 1.9.0 | 5.3.12 | 10/13 | 5 | boot, title, map-keyboard, map-gamepad, menu-keyboard, mouse-touch, effects, audio, scenes, save-load, battle, misc, map-idle | 0 |

Modes: `nwjs` = our fake NW.js environment (require/process/nw present), which is what the PS4 runtime will be;
`browser` = plain browser (games fall back to localStorage, WebAudio-only paths, etc.).

## Summary per area

| area | interfaces | members/keys |
|---|---|---|
| Window, timing, navigator | 3 | 19 |
| DOM (document, elements, events, CSS) | 14 | 56 |
| Canvas element + Canvas 2D | 6 | 40 |
| WebGL | 4 | 83 |
| Web Audio | 9 | 26 |
| Media elements | 2 | 12 |
| Loading (XHR, fetch, Image, Blob, URL, text codecs) | 10 | 35 |
| Storage | 11 | 26 |
| Input | 7 | 31 |
| Fonts | 3 | 7 |
| NW.js / Node shim | 6 | 73 |
| JS engine (Intl, locale, WebAssembly) | 2 | 5 |
| Feature probes (property looked up but absent) | 26 | 26 |

## 1. Window, timing, navigator

### Navigator

- [ ] `Navigator.languages [get]` — **4** — mz-visu — by lib:effekseer.min
- [ ] `Navigator.maxTouchPoints [get]` — **2** — mz-visu — by pixi(pixi)
- [ ] `Navigator.platform [get]` — **14** — all — by pixi(pixi)
- [ ] `Navigator.userAgent [get]` — **299k** — all — by core, pixi(pixi), lib:iphone-inline-video.browser, via core

### Performance

- [ ] `Performance.now` — **404k** — all — by core, via core, lib:fpsmeter, pixi(pixi), lib:effekseer.min, plugin:YEP_X_CoreUpdatesOpt

### Window

- [ ] `Window.cancelAnimationFrame` — **12** — mv-chasm, mv-chasm2, mv-yep — `i`×12 — by lib:fpsmeter, via core
- [ ] `Window.clearTimeout` — **1232** — all — `i`×1232 — by core, lib:fpsmeter, via core
- [ ] `Window.innerHeight [get]` — **35** — all — by core, plugin:YEP_CoreEngine
- [ ] `Window.innerWidth [get]` — **35** — all — by core, plugin:YEP_CoreEngine
- [ ] `Window.moveBy` — **7** — mv-chasm, mv-chasm2, mv-yep, mz-visu/nwjs — `i,i`×7 — by plugin:YEP_CoreEngine, core
- [ ] `Window.navigator [get]` — **454k** — all — by core, pixi(pixi), lib:iphone-inline-video.browser, lib:effekseer.min, via core
- [ ] `Window.onload [set]` — **6** — mv-chasm, mv-chasm2, mv-yep — `Window:fn`×6 — by core
- [ ] `Window.open` — **18** — mv-yep/browser — `s`×18 — by plugin:YEP_PatchNotes
- [ ] `Window.performance [get]` — **107k** — all — by core, via core, plugin:YEP_X_CoreUpdatesOpt, lib:effekseer.min, pixi(pixi), lib:fpsmeter
- [ ] `Window.requestAnimationFrame` — **77k** — all — `fn`×77k — by core, pixi(pixi), lib:fpsmeter, via core
- [ ] `Window.resizeBy` — **7** — mv-chasm, mv-chasm2, mv-yep, mz-visu/nwjs — `i,i`×7 — by plugin:YEP_CoreEngine, core
- [ ] `Window.scrollTo` — **10** — mz-visu — `i,i`×10 — by core
- [ ] `Window.setInterval` — **2** — mz-visu — `fn,<200`×2 — by lib:effekseer.min, via core
- [ ] `Window.setTimeout` — **2784** — all — `fn,<200`×2312, `fn,>=200`×435, `fn,u`×35, `fn,<20`×2 — by core, lib:fpsmeter, via core, plugin:VisuMZ_1_SaveCore, plugin:VisuMZ_1_EventsMoveCore

## 2. DOM (document, elements, events, CSS)

### Document

- [ ] `Document.body [get]` — **434** — all — by core
- [ ] `Document.createElement` — **22k** — all — `canvas`×22k, `div`×196, `script`×150, `video`×8, `audio`×8, `p`×6 — by core, pixi(pixi), lib:fpsmeter, via core
- [ ] `Document.createTextNode` — **6** — mv-chasm, mv-chasm2, mv-yep — `s`×6 — by core
- [ ] `Document.currentScript [get]` — **11** — mz-visu — by lib:effekseer.min, core, lib:vorbisdecoder
- [ ] `Document.getElementById` — **210** — mz-visu — `"loadingSpinner"`×210 — by core
- [ ] `Document.getElementsByTagName` — **12** — mv-chasm, mv-chasm2, mv-yep — `"*"`×6, `"script"`×6 — by core
- [ ] `Document.hasFocus` — **30k** — mz-visu — by core
- [ ] `Document.head [get]` — **6** — mv-chasm, mv-chasm2, mv-yep — by lib:iphone-inline-video.browser
- [ ] `Document.title [set]` — **65** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `""`×61, `"VisuStella MZ"`×4 — by plugin:MadeWithMv, core
- [ ] `Document.visibilityState [get]` — **8** — all — by core
- [ ] `Document.webkitCancelFullScreen` — **8** — all — by core
- [ ] `Document.webkitFullscreenElement [get]` — **23** — all — by core

### DOMRect

- [ ] `DOMRect.height [get]` — **1274** — all — by pixi(pixi)
- [ ] `DOMRect.width [get]` — **1274** — all — by pixi(pixi)

### DOMRectReadOnly

- [ ] `DOMRectReadOnly.left [get]` — **1274** — all — by pixi(pixi)
- [ ] `DOMRectReadOnly.top [get]` — **1274** — all — by pixi(pixi)

### DOMStringList

- [ ] `DOMStringList.contains` — **2** — mz-visu — `s`×2 — by lib:localforage.min

### Element

- [ ] `Element.clientHeight [get]` — **6** — mv-chasm, mv-chasm2, mv-yep — by lib:fpsmeter, via core
- [ ] `Element.getBoundingClientRect` — **1274** — all — by pixi(pixi)
- [ ] `Element.getElementsByTagName` — **8** — all — `"*"`×8 — by core
- [ ] `Element.id [set]` — **60** — all — `"ErrorPrinter"`×6, `"GameCanvas"`×6, `"GameVideo"`×6, `"UpperCanvas"`×6, `"modeTextBack"`×6, `"modeText"`×6, `"loadingSpinner"`×4, `"loadingSpinnerImage"`×4 (+8 more) — by core
- [ ] `Element.innerHTML [set]` — **14** — all — `HTMLDivElement:s`×12, `HTMLParagraphElement:s`×2 — by core, plugin:YEP_CoreEngine
- [ ] `Element.outerHTML [get]` — **4** — mz-visu — by core
- [ ] `Element.setAttribute` — **8** — all — `"playsinline",s`×8 — by core
- [ ] `Element.webkitRequestFullScreen` — **8** — all — `u`×8 — by core
- [ ] `global Element [get]` — **8** — all — by core

### Event

- [ ] `Event.preventDefault` — **1163** — all — by core
- [ ] `Event.target [get]` — **104** — all — by pixi(pixi)

### EventTarget

- [ ] `EventTarget.addEventListener` — **554** — all — `HTMLImageElement:error`×138, `HTMLImageElement:load`×136, `document:keydown`×40, `document:mousedown`×24, `document:touchend`×24, `window:blur`×10, `window:error`×10, `HTMLCanvasElement:webglcontextlost,b`×8 (+26 more) — by core, pixi(pixi), via core, lib:vorbisdecoder, plugin:VisuMZ_0_CoreEngine
- [ ] `EventTarget.removeEventListener` — **276** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `HTMLImageElement:error`×138, `HTMLImageElement:load`×136, `window:resize`×2 — by core, pixi(pixi), via core

### HTMLCollection

- [ ] `HTMLCollection.length [get]` — **712** — all — by core

### HTMLElement

- [ ] `HTMLElement.offsetLeft [get]` — **278** — all — by core
- [ ] `HTMLElement.offsetTop [get]` — **278** — all — by core
- [ ] `HTMLElement.oncontextmenu [set]` — **438** — all — `HTMLScriptElement:fn`×236, `HTMLDivElement:fn`×174, `HTMLCanvasElement:fn`×14, `HTMLVideoElement:fn`×8, `HTMLParagraphElement:fn`×6 — by core
- [ ] `HTMLElement.onended [set]` — **3** — mv-chasm — `HTMLVideoElement:fn`×3 — by core
- [ ] `HTMLElement.onerror [set]` — **749** — all — `HTMLImageElement:null`×352, `HTMLImageElement:fn`×244, `HTMLScriptElement:fn`×150, `HTMLVideoElement:fn`×3 — by core, pixi(pixi), via core, plugin:VisuMZ_0_CoreEngine
- [ ] `HTMLElement.onload [set]` — **620** — mv-chasm/nwjs, mv-yep, mz-visu — `HTMLImageElement:null`×352, `HTMLImageElement:fn`×244, `HTMLScriptElement:fn`×24 — by pixi(pixi), via core, core, plugin:VisuMZ_0_CoreEngine
- [ ] `HTMLElement.onloadeddata [set]` — **3** — mv-chasm — `HTMLVideoElement:fn`×3 — by core
- [ ] `HTMLElement.style [get]` — **39k** — all — by core, lib:fpsmeter, via core, lib:iphone-inline-video.browser, pixi(pixi), plugin:VisuMZ_1_OptionsCore

### HTMLScriptElement

- [ ] `HTMLScriptElement.async [set]` — **150** — all — `b`×150 — by core
- [ ] `HTMLScriptElement.defer [set]` — **44** — mz-visu — `b`×44 — by core
- [ ] `HTMLScriptElement.src [get]` — **13** — all — by core, lib:vorbisdecoder, lib:effekseer.min
- [ ] `HTMLScriptElement.src [set]` — **150** — all — `js/plugins/*.js`×126, `js/*.js`×14, `js/libs/*.js`×10 — by core
- [ ] `HTMLScriptElement.type [set]` — **150** — all — `"text/javascript"`×150 — by core

### Node

- [ ] `Node.appendChild` — **464** — all — `HTMLDivElement<-HTMLDivElement`×152, `body<-HTMLScriptElement`×150, `body<-HTMLDivElement`×128, `body<-HTMLCanvasElement`×14, `body<-HTMLVideoElement`×8, `body<-HTMLParagraphElement`×6, `HTMLDivElement<-Text`×6 — by core, lib:fpsmeter, via core
- [ ] `Node.parentElement [get]` — **1274** — all — by pixi(pixi)
- [ ] `Node.removeChild` — **106** — mz-visu — `body<-HTMLDivElement`×106 — by core
- [ ] `Node.textContent [get]` — **6** — mv-chasm, mv-chasm2, mv-yep — by lib:fpsmeter
- [ ] `Node.textContent [set]` — **2690** — all — `HTMLDivElement:s`×2690 — by lib:fpsmeter, core, via core

### Object

- [ ] `Object.bindVertexArrayOES` — **201k** — all — `WebGLObject`×201k, `null`×134 — by via core, lib:effekseer.min, pixi(pixi), via plugin:VisuMZ_0_CoreEngine
- [ ] `Object.createVertexArrayOES` — **212** — mz-visu — by lib:effekseer.min, via core
- [ ] `Object.deleteVertexArrayOES` — **164** — mz-visu — `WebGLObject`×164 — by lib:effekseer.min, via core
- [ ] `Object.loseContext` — **8** — all — by pixi(pixi), via core

### ReadableStreamDefaultReader

- [ ] `ReadableStreamDefaultReader.read` — **84** — mz-visu — by core

### Worker

- [ ] `global Worker [get]` — **2** — mz-visu — by lib:vorbisdecoder
- [ ] `new Worker` — **2** — mz-visu — `js/libs/*.js`×2 — by lib:vorbisdecoder

## 3. Canvas element + Canvas 2D

### CanvasGradient

- [ ] `CanvasGradient.addColorStop` — **36k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `i,s`×36k — by core

### CanvasRenderingContext2D

- [ ] `CanvasRenderingContext2D.arc` — **125** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `i,i,i,i,f,b`×125 — by core
- [ ] `CanvasRenderingContext2D.beginPath` — **125** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core
- [ ] `CanvasRenderingContext2D.clearRect` — **35k** — all — `i,i,i,i`×35k — by core
- [ ] `CanvasRenderingContext2D.createLinearGradient` — **18k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `i,i,i,i`×18k, `i,f,i,f`×69 — by core
- [ ] `CanvasRenderingContext2D.drawImage` — **66k** — all — `9:HTMLCanvasElement`×63k, `9:HTMLImageElement`×3162, `3:HTMLCanvasElement`×169, `3:HTMLImageElement`×26 — by core, pixi(pixi)
- [ ] `CanvasRenderingContext2D.fill` — **125** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core
- [ ] `CanvasRenderingContext2D.fillRect` — **38k** — all — `i,i,i,i`×38k, `i,f,i,i`×138, `f,i,i,i`×32 — by core, pixi(pixi)
- [ ] `CanvasRenderingContext2D.fillStyle [set]` — **89k** — all — `#hex6`×69k, `CanvasGradient`×18k, `name:white`×636, `rgba()`×593, `name:black`×228, `rgb()`×168 — by core, pixi(pixi)
- [ ] `CanvasRenderingContext2D.fillText` — **50k** — mv-yep, mz-visu — `maxWidth`×50k, `maxWidth,nonASCII`×559 — by core
- [ ] `CanvasRenderingContext2D.font [set]` — **71k** — mv-yep, mz-visu — `"28px GameFont, Verdana, Arial, Courier New"`×19k, `"26px rmmz-mainfont, Verdana, sans-serif"`×15k, `"24px rmmz-mainfont, Verdana, sans-serif"`×14k, `"20px rmmz-numberfont, rmmz-mainfont, Verdana, sans-serif"`×14k, `"22px rmmz-mainfont, Verdana, sans-serif"`×2866, `"28px GameFont"`×2332, `"20px GameFont, Verdana, Arial, Courier New"`×1732, `"18px rmmz-mainfont, Verdana, sans-serif"`×936 (+6 more) — by core, plugin:VisuMZ_0_CoreEngine
- [ ] `CanvasRenderingContext2D.getImageData` — **19k** — all — `4args`×19k — by core, pixi(pixi), via core
- [ ] `CanvasRenderingContext2D.globalAlpha [get]` — **50k** — mv-yep, mz-visu — by core
- [ ] `CanvasRenderingContext2D.globalAlpha [set]` — **109k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `i`×103k, `f`×5622 — by core
- [ ] `CanvasRenderingContext2D.globalCompositeOperation [set]` — **63k** — all — `"source-over"`×63k, `"lighter"`×334, `"difference"`×118, `"saturation"`×62, `"copy"`×56, `"source-atop"`×56, `"destination-in"`×56, `"multiply"`×6 — by core, pixi(pixi)
- [ ] `CanvasRenderingContext2D.imageSmoothingEnabled [set]` — **1060** — mv-yep, mz-visu — `b`×606, `u`×454 — by plugin:VisuMZ_0_CoreEngine, plugin:YEP_ItemCore
- [ ] `CanvasRenderingContext2D.lineJoin [set]` — **50k** — mv-yep, mz-visu — `"round"`×50k — by core
- [ ] `CanvasRenderingContext2D.lineWidth [set]` — **50k** — mv-yep, mz-visu — `i`×50k — by core
- [ ] `CanvasRenderingContext2D.measureText` — **20k** — mv-yep, mz-visu — `ascii`×20k, `nonASCII`×826 — by core, plugin:VisuMZ_0_CoreEngine
- [ ] `CanvasRenderingContext2D.putImageData` — **528** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `3args`×528 — by pixi(pixi), via core, core
- [ ] `CanvasRenderingContext2D.restore` — **111k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core, plugin:VisuMZ_0_CoreEngine
- [ ] `CanvasRenderingContext2D.save` — **111k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core, plugin:VisuMZ_0_CoreEngine
- [ ] `CanvasRenderingContext2D.strokeRect` — **1833** — mz-visu — `i,i,i,i`×1833 — by core
- [ ] `CanvasRenderingContext2D.strokeStyle [set]` — **52k** — mv-yep, mz-visu — `rgba()`×52k, `name:black`×9 — by core
- [ ] `CanvasRenderingContext2D.strokeText` — **50k** — mv-yep, mz-visu — `maxWidth`×50k, `maxWidth,nonASCII`×559 — by core
- [ ] `CanvasRenderingContext2D.textAlign [set]` — **50k** — mv-yep, mz-visu — `"right"`×18k, `u`×15k, `"left"`×14k, `"center"`×2340, `36`×16 — by core
- [ ] `CanvasRenderingContext2D.textBaseline [set]` — **50k** — mv-yep, mz-visu — `"alphabetic"`×50k — by core

### HTMLCanvasElement

- [ ] `global HTMLCanvasElement [get]` — **8516** — mz-visu — by pixi(pixi), via core
- [ ] `HTMLCanvasElement.getContext` — **22k** — all — `2d`×22k, `webgl {"stencil":true,"failIfMajorPerformanceCaveat":true}`×8, `webgl {"alpha":false,"antialias":false,"premultipliedAlpha":false,"stencil":true,"preserveDrawingBuffer":false}`×8, `webgl`×2, `webgl2 {}`×2, `webgl {}`×2, `webgl2 {"alpha":false,"antialias":false,"premultipliedAlpha":false,"stencil":true,"preserveDrawingBuffer":false}`×2 — by core, pixi(pixi), via core
- [ ] `HTMLCanvasElement.height [get]` — **735k** — all — by core, pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine
- [ ] `HTMLCanvasElement.height [set]` — **27k** — all — `1`×8117, `0`×5694, `36`×2433, `32`×1496, `2`×1230, `72`×1149, `64`×805, `624`×605 (+86 more) — by core, pixi(pixi), via core, pixi(pixi-tilemap)
- [ ] `HTMLCanvasElement.width [get]` — **765k** — all — by core, pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine
- [ ] `HTMLCanvasElement.width [set]` — **27k** — all — `1`×8697, `0`×5694, `2`×1359, `816`×1045, `808`×827, `128`×764, `232`×586, `240`×498 (+124/215 overflow more) — by core, pixi(pixi), via core, pixi(pixi-tilemap)

### ImageBitmap

- [ ] `global ImageBitmap [get]` — **207** — mz-visu — by pixi(pixi), via core

### OffscreenCanvas

- [ ] `global OffscreenCanvas [get]` — **8518** — mz-visu — by pixi(pixi), via core
- [ ] `new OffscreenCanvas` — **2** — mz-visu — `i,i`×2 — by pixi(pixi)
- [ ] `OffscreenCanvas.getContext` — **4** — mz-visu — `2d`×4 — by pixi(pixi)
- [ ] `OffscreenCanvas.height [set]` — **2** — mz-visu — `i`×2 — by pixi(pixi)
- [ ] `OffscreenCanvas.width [set]` — **2** — mz-visu — `i`×2 — by pixi(pixi)

### TextMetrics

- [ ] `TextMetrics.width [get]` — **20k** — mv-yep, mz-visu — by core, plugin:VisuMZ_0_CoreEngine

## 4. WebGL

### WebGL2RenderingContext

- [ ] `global WebGL2RenderingContext [get]` — **4** — mz-visu — by pixi(pixi), via core

### WebGLActiveInfo

- [ ] `WebGLActiveInfo.name [get]` — **2080** — all — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLActiveInfo.size [get]` — **2636** — all — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLActiveInfo.type [get]` — **994** — all — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine

### WebGLRenderingContext

- [ ] `global WebGLRenderingContext [get]` — **20** — all — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.activeTexture` — **666k** — all — `TEXTURE0`×244k, `TEXTURE1`×133k, `TEXTURE2`×86k, `TEXTURE3`×41k, `TEXTURE9`×11k, `TEXTURE6`×11k, `TEXTURE8`×11k, `TEXTURE10`×11k (+24 more) — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.attachShader` — **336** — all — `WebGLProgram,WebGLShader`×336 — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.bindAttribLocation` — **30** — mz-visu — `aVertexPosition`×12, `aTextureCoord`×6, `aTextureId`×4, `aColor`×2, `aFrame`×2, `aSource`×2, `aDest`×2 — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.bindBuffer` — **1.3M** — all — `ARRAY_BUFFER,WebGLBuffer`×915k, `ELEMENT_ARRAY_BUFFER,WebGLBuffer`×400k, `ARRAY_BUFFER,null`×28, `ELEMENT_ARRAY_BUFFER,null`×10 — by via core, pixi(pixi), lib:effekseer.min, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.bindFramebuffer` — **558k** — all — `FRAMEBUFFER,WebGLFramebuffer`×408k, `FRAMEBUFFER,null`×151k — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.bindRenderbuffer` — **2** — mz-visu — `RENDERBUFFER,WebGLRenderbuffer`×2 — by pixi(pixi), via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.bindTexture` — **922k** — all — `TEXTURE_2D,WebGLTexture`×922k, `TEXTURE_2D,null`×4, `TEXTURE_CUBE_MAP,WebGLTexture`×2 — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine, lib:effekseer.min
- [ ] `WebGLRenderingContext.blendEquationSeparate` — **66** — mz-visu — `FUNC_ADD,FUNC_ADD`×66 — by via core, lib:effekseer.min, pixi(pixi)
- [ ] `WebGLRenderingContext.blendFunc` — **53k** — all — `ONE,ONE_MINUS_SRC_ALPHA`×27k, `NONE,ONE`×26k, `ONE,DST_ALPHA`×300, `ONE,ONE`×167 — by pixi(pixi), via core, plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.blendFuncSeparate` — **42** — mz-visu — `SRC_ALPHA,ONE_MINUS_SRC_ALPHA,ONE,ONE`×22, `SRC_ALPHA,ONE,ONE,ONE`×20 — by lib:effekseer.min, via core
- [ ] `WebGLRenderingContext.bufferData` — **46k** — all — `ARRAY_BUFFER,ArrayBuffer,STREAM_DRAW`×46k, `ARRAY_BUFFER,Float32Array,STATIC_DRAW`×322, `ELEMENT_ARRAY_BUFFER,Uint16Array,STATIC_DRAW`×182, `ELEMENT_ARRAY_BUFFER,Float32Array,STATIC_DRAW`×164, `ARRAY_BUFFER,Uint8Array,STREAM_DRAW`×20, `ARRAY_BUFFER,ArrayBuffer,DYNAMIC_DRAW`×9, `ELEMENT_ARRAY_BUFFER,Uint16Array,DYNAMIC_DRAW`×9, `ELEMENT_ARRAY_BUFFER,Uint8Array,DYNAMIC_DRAW`×4 (+2 more) — by pixi(pixi), via core, lib:effekseer.min, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.bufferSubData` — **703k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `ARRAY_BUFFER,i,ArrayBuffer`×300k, `ARRAY_BUFFER,i,Float32Array`×248k, `ELEMENT_ARRAY_BUFFER,i,Uint16Array`×155k — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.canvas [get]` — **4** — mz-visu — by lib:effekseer.min, via core
- [ ] `WebGLRenderingContext.clear` — **333k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `COLOR\|DEPTH`×324k, `STENCIL`×8793 — by pixi(pixi), via core, plugin:VisuMZ_0_CoreEngine, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.clearColor` — **324k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `i,i,i,i`×324k — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.clearStencil` — **8793** — mz-visu — `i`×8793 — by plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.compileShader` — **344** — all — `WebGLShader`×344 — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.createBuffer` — **616** — all — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.createFramebuffer` — **235** — all — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine, lib:effekseer.min
- [ ] `WebGLRenderingContext.createProgram` — **168** — all — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.createRenderbuffer` — **2** — mz-visu — by pixi(pixi), via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.createShader` — **344** — all — `FRAGMENT_SHADER`×176, `VERTEX_SHADER`×168 — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.createTexture` — **6278** — all — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine, lib:effekseer.min
- [ ] `WebGLRenderingContext.cullFace` — **22** — mz-visu — `FRONT_AND_BACK`×22 — by lib:effekseer.min, via core
- [ ] `WebGLRenderingContext.deleteBuffer` — **427** — mv-chasm/nwjs, mv-yep, mz-visu — `WebGLBuffer`×427 — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.deleteFramebuffer` — **157** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `WebGLFramebuffer`×157 — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.deleteProgram` — **20** — mz-visu — `WebGLProgram`×20 — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.deleteShader` — **336** — all — `WebGLShader`×336 — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.deleteTexture` — **5719** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `WebGLTexture`×5719 — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.depthFunc` — **22** — mz-visu — `LEQUAL`×22 — by lib:effekseer.min, via core
- [ ] `WebGLRenderingContext.depthMask` — **22** — mz-visu — `b`×22 — by lib:effekseer.min, via core
- [ ] `WebGLRenderingContext.disable` — **431k** — all — `SCISSOR_TEST`×245k, `STENCIL_TEST`×177k, `BLEND`×8800, `CULL_FACE`×74, `DEPTH_TEST`×52, `POLYGON_OFFSET_FILL`×24 — by pixi(pixi), via core, plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.disableVertexAttribArray` — **197k** — mv-chasm, mv-chasm2, mv-yep — `i`×197k — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.drawElements` — **617k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `TRIANGLES,i,UNSIGNED_SHORT,i`×563k, `TRIANGLE_STRIP,i,UNSIGNED_SHORT,i`×54k, `TRIANGLES,i,UNSIGNED_INT,i`×20 — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine, lib:effekseer.min
- [ ] `WebGLRenderingContext.enable` — **206k** — all — `SCISSOR_TEST`×188k, `BLEND`×8896, `STENCIL_TEST`×8793, `DEPTH_TEST`×20 — by via core, pixi(pixi), plugin:VisuMZ_0_CoreEngine, lib:effekseer.min
- [ ] `WebGLRenderingContext.enableVertexAttribArray` — **249k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `i`×249k — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.flush` — **67k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core, pixi(pixi), via core
- [ ] `WebGLRenderingContext.framebufferRenderbuffer` — **2** — mz-visu — `FRAMEBUFFER,DEPTH_STENCIL_ATTACHMENT,RENDERBUFFER,WebGLRenderbuffer`×2 — by pixi(pixi), via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.framebufferTexture2D` — **229** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `FRAMEBUFFER,COLOR_ATTACHMENT0,TEXTURE_2D,WebGLTexture,i`×229 — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.frontFace` — **30** — all — `CCW`×30 — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.generateMipmap` — **22** — mv-yep, mz-visu — `TEXTURE_2D`×22 — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.getActiveAttrib` — **332** — all — `WebGLProgram,i`×332 — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.getActiveUniform` — **1318** — all — `WebGLProgram,i`×1318 — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.getAttribLocation` — **508** — all — `aVertexPosition`×110, `aTextureCoord`×104, `Input_Pos`×44, `Input_Color`×44, `Input_UV`×36, `Input_Normal`×20, `Input_Tangent`×20, `aColor`×18 (+14 more) — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.getContextAttributes` — **10** — all — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.getExtension` — **96** — all — `OES_vertex_array_object`×14, `WEBGL_lose_context`×10, `WEBGL_draw_buffers`×8, `OES_element_index_uint`×6, `ANGLE_instanced_arrays`×6, `WEBGL_depth_texture`×4, `EXT_texture_filter_anisotropic`×4, `OES_texture_float`×4 (+16 more) — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.getParameter` — **104** — all — `TEXTURE_BINDING_2D`×38, `MAX_TEXTURE_IMAGE_UNITS`×18, `ARRAY_BUFFER_BINDING`×8, `ELEMENT_ARRAY_BUFFER_BINDING`×8, `VERTEX_ARRAY_BINDING`×8, `MAX_VERTEX_ATTRIBS`×6, `ACTIVE_TEXTURE`×4, `MAX_VARYING_VECTORS`×2 (+6 more) — by via core, lib:effekseer.min, pixi(pixi)
- [ ] `WebGLRenderingContext.getProgramParameter` — **452** — all — `WebGLProgram,LINK_STATUS`×168, `WebGLProgram,ACTIVE_UNIFORMS`×154, `WebGLProgram,ACTIVE_ATTRIBUTES`×130 — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.getShaderParameter` — **276** — all — `WebGLShader,COMPILE_STATUS`×276 — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.getShaderPrecisionFormat` — **2** — mz-visu — `FRAGMENT_SHADER,HIGH_FLOAT`×2 — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.getSupportedExtensions` — **4** — mz-visu — `undefined`×4 — by lib:effekseer.min, via core
- [ ] `WebGLRenderingContext.getUniformLocation` — **1294** — all — `projectionMatrix`×122, `uSampler`×96, `uColor`×80, `uTransform`×56, `mapMatrix`×36, `translationMatrix`×28, `uClampOffset`×26, `uClampFrame`×24 (+64/18 overflow more) — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.isContextLost` — **67k** — all — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.linkProgram` — **168** — all — `WebGLProgram`×168 — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.pixelStorei` — **15k** — all — `UNPACK_PREMULTIPLY_ALPHA_WEBGL=true`×13k, `UNPACK_PREMULTIPLY_ALPHA_WEBGL=1`×835, `UNPACK_PREMULTIPLY_ALPHA_WEBGL=0`×738, `UNPACK_PREMULTIPLY_ALPHA_WEBGL=false`×262, `UNPACK_FLIP_Y_WEBGL=false`×34 — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine, core, pixi(pixi-tilemap), lib:effekseer.min
- [ ] `WebGLRenderingContext.readPixels` — **157** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `i,i,i,i,RGBA,UNSIGNED_BYTE,Uint8Array`×157 — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.renderbufferStorage` — **2** — mz-visu — `RENDERBUFFER,DEPTH_STENCIL,i,i`×2 — by pixi(pixi), via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.scissor` — **188k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep — `i,i,i,i`×187k, `i,f,i,f`×783 — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.shaderSource` — **344** — all — `src#17`×26, `src#5`×20, `src#15`×14, `src#25`×14, `src#2`×10, `src#3`×10, `src#6`×10, `src#7`×10 (+31 more) — by via core, pixi(pixi), lib:effekseer.min, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.stencilFunc` — **52k** — mz-visu — `EQUAL,i,i`×26k, `ALWAYS,i,i`×26k — by plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.stencilOp` — **52k** — mz-visu — `KEEP,KEEP,KEEP`×26k, `REPLACE,REPLACE,REPLACE`×26k — by plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.texImage2D` — **6415** — all — `6:TEXTURE_2D,lvl0,RGBA,RGBA,UNSIGNED_BYTE,HTMLCanvasElement\|pm=1,flip=0,cs=1`×5745, `6:TEXTURE_2D,lvl0,RGBA,RGBA,UNSIGNED_BYTE,HTMLImageElement\|pm=1,flip=0,cs=1`×281, `9:TEXTURE_2D,lvl0,RGBA,w,h,b0,RGBA,UNSIGNED_BYTE,null\|pm=0,flip=0,cs=1`×264, `9:TEXTURE_2D,lvl0,RGBA,w,h,b0,RGBA,UNSIGNED_BYTE,null\|pm=1,flip=0,cs=1`×105, `9:TEXTURE_2D,lvl0,RGBA,w,h,b0,RGBA,UNSIGNED_BYTE,Uint8Array\|pm=0,flip=0,cs=1`×6, `9:TEXTURE_CUBE_MAP_POSITIVE_X,lvl0,RGBA,w,h,b0,RGBA,UNSIGNED_BYTE,null\|pm=0,flip=0,cs=1`×2, `9:TEXTURE_CUBE_MAP_NEGATIVE_X,lvl0,RGBA,w,h,b0,RGBA,UNSIGNED_BYTE,null\|pm=0,flip=0,cs=1`×2, `9:TEXTURE_CUBE_MAP_POSITIVE_Y,lvl0,RGBA,w,h,b0,RGBA,UNSIGNED_BYTE,null\|pm=0,flip=0,cs=1`×2 (+4 more) — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine, lib:effekseer.min
- [ ] `WebGLRenderingContext.texParameteri` — **50k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `TEXTURE_2D,TEXTURE_WRAP_S,CLAMP_TO_EDGE`×12k, `TEXTURE_2D,TEXTURE_WRAP_T,CLAMP_TO_EDGE`×12k, `TEXTURE_2D,TEXTURE_MAG_FILTER,LINEAR`×11k, `TEXTURE_2D,TEXTURE_MIN_FILTER,LINEAR`×11k, `TEXTURE_2D,TEXTURE_MIN_FILTER,NEAREST`×1959, `TEXTURE_2D,TEXTURE_MAG_FILTER,NEAREST`×1959, `TEXTURE_2D,TEXTURE_WRAP_S,REPEAT`×40, `TEXTURE_2D,TEXTURE_WRAP_T,REPEAT`×40 (+3 more) — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.texSubImage2D` — **8689** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `7:TEXTURE_2D,lvl0,x,y,RGBA,UNSIGNED_BYTE,HTMLCanvasElement\|pm=1,flip=0,cs=1`×7135, `9:TEXTURE_2D,lvl0,x,y,w,h,RGBA,UNSIGNED_BYTE,Uint8Array\|pm=0,flip=0,cs=1`×751, `7:TEXTURE_2D,lvl0,x,y,RGBA,UNSIGNED_BYTE,HTMLImageElement\|pm=1,flip=0,cs=1`×719, `9:TEXTURE_2D,lvl0,x,y,w,h,RGBA,UNSIGNED_BYTE,Uint8Array\|pm=1,flip=0,cs=1`×84 — by via core, pixi(pixi), pixi(pixi-tilemap), via plugin:VisuMZ_0_CoreEngine, core
- [ ] `WebGLRenderingContext.uniform1f` — **27k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `WebGLUniformLocation,i`×27k, `WebGLUniformLocation,f`×8 — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.uniform1fv` — **26k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep — `WebGLUniformLocation,Array(20)`×15k, `WebGLUniformLocation,Float32Array`×12k — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.uniform1i` — **24** — mz-visu — `WebGLUniformLocation,i`×24 — by via core, lib:effekseer.min, pixi(pixi)
- [ ] `WebGLRenderingContext.uniform1iv` — **29k** — all — `WebGLUniformLocation,Array(4)`×29k, `WebGLUniformLocation,Array(2)`×54, `WebGLUniformLocation,Array(32)`×6, `WebGLUniformLocation,Int32Array`×2 — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.uniform2f` — **59k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep — `WebGLUniformLocation,i,i`×59k — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.uniform2fv` — **24** — mv-chasm, mv-chasm2, mv-yep — `WebGLUniformLocation,Array(8)`×24 — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.uniform4f` — **116k** — all — `WebGLUniformLocation,i,i,i,f`×50k, `WebGLUniformLocation,i,i,i,i`×40k, `WebGLUniformLocation,f,f,f,f`×24k, `WebGLUniformLocation,i,i,f,f`×1906, `WebGLUniformLocation,i,i,f,i`×61, `WebGLUniformLocation,f,f,f,i`×37 — by pixi(pixi), via core
- [ ] `WebGLRenderingContext.uniform4fv` — **380** — mz-visu — `WebGLUniformLocation,Float32Array`×380 — by lib:effekseer.min, via core
- [ ] `WebGLRenderingContext.uniformMatrix3fv` — **1.1M** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `WebGLUniformLocation,b,Float32Array`×1.1M — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine
- [ ] `WebGLRenderingContext.uniformMatrix4fv` — **40** — mz-visu — `WebGLUniformLocation,b,Float32Array`×40 — by lib:effekseer.min, via core
- [ ] `WebGLRenderingContext.useProgram` — **457k** — all — `WebGLProgram`×457k, `null`×20 — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine, lib:effekseer.min
- [ ] `WebGLRenderingContext.vertexAttribPointer` — **785k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `i,i,FLOAT,b,i,i`×575k, `i,i,UNSIGNED_BYTE,b,i,i`×105k, `i,i,UNSIGNED_SHORT,b,i,i`×105k — by via core, pixi(pixi), lib:effekseer.min
- [ ] `WebGLRenderingContext.viewport` — **237k** — all — `i,i,i,i`×237k — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine

### WebGLShaderPrecisionFormat

- [ ] `WebGLShaderPrecisionFormat.precision [get]` — **2** — mz-visu — by pixi(pixi), via core

## 5. Web Audio

### AudioBuffer

- [ ] `AudioBuffer.duration [get]` — **1717** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core

### AudioBufferSourceNode

- [ ] `AudioBufferSourceNode.buffer [get]` — **1516** — mz-visu — by core
- [ ] `AudioBufferSourceNode.buffer [set]` — **1283** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `AudioBuffer`×1283 — by core
- [ ] `AudioBufferSourceNode.loop [get]` — **904** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep — by core
- [ ] `AudioBufferSourceNode.loop [set]` — **1283** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `b`×1283 — by core
- [ ] `AudioBufferSourceNode.loopEnd [set]` — **1283** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `f`×1279, `i`×4 — by core
- [ ] `AudioBufferSourceNode.loopStart [set]` — **1283** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `i`×1269, `f`×14 — by core
- [ ] `AudioBufferSourceNode.playbackRate [get]` — **1283** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core
- [ ] `AudioBufferSourceNode.start` — **1289** — all — `2args`×1283, `1args`×6 — by core

### AudioContext

- [ ] `global AudioContext [get]` — **20** — all — by core, lib:effekseer.min, via core
- [ ] `new AudioContext` — **10** — all — by core, lib:effekseer.min, via core

### AudioNode

- [ ] `AudioNode.connect` — **3891** — all — `GainNode`×2598, `PannerNode`×1283, `AudioDestinationNode`×10 — by core, lib:effekseer.min, via core

### AudioParam

- [ ] `AudioParam.linearRampToValueAtTime` — **23** — mv-chasm/nwjs, mv-yep, mz-visu — `i,f`×18, `f,f`×5 — by core
- [ ] `AudioParam.setValueAtTime` — **5336** — all — `f,f`×4186, `i,f`×1141, `i,i`×8, `f,i`×1 — by core

### AudioScheduledSourceNode

- [ ] `AudioScheduledSourceNode.onended [set]` — **377** — mz-visu — `AudioBufferSourceNode:null`×377 — by core
- [ ] `AudioScheduledSourceNode.stop` — **1278** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `1args`×901, `0args`×377 — by core

### BaseAudioContext

- [ ] `BaseAudioContext.createBufferSource` — **1289** — all — by core
- [ ] `BaseAudioContext.createGain` — **1325** — all — by core, lib:effekseer.min, via core
- [ ] `BaseAudioContext.createPanner` — **1283** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core
- [ ] `BaseAudioContext.currentTime [get]` — **8735** — all — by core
- [ ] `BaseAudioContext.decodeAudioData` — **201** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `ArrayBuffer,fn <64K`×124, `ArrayBuffer <64K`×24, `ArrayBuffer,fn >=1M`×19, `ArrayBuffer,fn <1M`×18, `ArrayBuffer <1M`×16 — by core
- [ ] `BaseAudioContext.destination [get]` — **10** — all — by core, lib:effekseer.min, via core
- [ ] `BaseAudioContext.state [get]` — **2190** — all — by core

### GainNode

- [ ] `GainNode.gain [get]` — **4053** — all — by core

### PannerNode

- [ ] `PannerNode.panningModel [set]` — **1283** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `"equalpower"`×1283 — by core
- [ ] `PannerNode.setPosition` — **4019** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `i,i,i`×4013, `f,i,f`×6 — by core

## 6. Media elements

### HTMLMediaElement

- [ ] `HTMLMediaElement.canPlayType` — **512** — all — `"audio/ogg; codecs="vorbis""`×499, `"audio/ogg"`×6, `"audio/mp4"`×6, `"video/webm"`×1 — by core
- [ ] `HTMLMediaElement.load` — **3** — mv-chasm — by core
- [ ] `HTMLMediaElement.paused [get]` — **684** — mv-chasm, mz-visu — by core
- [ ] `HTMLMediaElement.play` — **11** — all — by core
- [ ] `HTMLMediaElement.src [get]` — **547** — mz-visu — by core
- [ ] `HTMLMediaElement.src [set]` — **3** — mv-chasm — `movies/*.webm`×3 — by core
- [ ] `HTMLMediaElement.volume [set]` — **6** — mv-chasm, mv-chasm2, mv-yep — `i`×6 — by core

### HTMLVideoElement

- [ ] `global HTMLVideoElement [get]` — **8516** — mz-visu — by pixi(pixi), via core
- [ ] `HTMLVideoElement.height [get]` — **36** — mv-chasm, mv-chasm2, mv-yep — by core
- [ ] `HTMLVideoElement.height [set]` — **36** — mv-chasm, mv-chasm2, mv-yep — `i`×36 — by core
- [ ] `HTMLVideoElement.width [get]` — **36** — mv-chasm, mv-chasm2, mv-yep — by core
- [ ] `HTMLVideoElement.width [set]` — **36** — mv-chasm, mv-chasm2, mv-yep — `i`×36 — by core

## 7. Loading (XHR, fetch, Image, Blob, URL, text codecs)

### Blob

- [ ] `global Blob [get]` — **27** — mv-chasm/nwjs — by core
- [ ] `new Blob` — **27** — mv-chasm/nwjs — `[ArrayBuffer]`×27 — by core

### HTMLImageElement

- [ ] `global HTMLImageElement [get]` — **414** — mz-visu — by pixi(pixi), via core
- [ ] `HTMLImageElement.complete [get]` — **612** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by pixi(pixi), via core
- [ ] `HTMLImageElement.crossOrigin [set]` — **2** — mz-visu — `""`×2 — by lib:effekseer.min
- [ ] `HTMLImageElement.height [get]` — **567k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core, pixi(pixi), via core
- [ ] `HTMLImageElement.naturalHeight [get]` — **1433** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by pixi(pixi), via core, core, pixi(pixi-tilemap), via plugin:VisuMZ_0_CoreEngine
- [ ] `HTMLImageElement.naturalWidth [get]` — **1433** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by pixi(pixi), via core, core, pixi(pixi-tilemap), via plugin:VisuMZ_0_CoreEngine
- [ ] `HTMLImageElement.src [get]` — **825** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by pixi(pixi), via core, core
- [ ] `HTMLImageElement.src [set]` — **352** — all — `img/characters/*.png`×86, `img/tilesets/*.png`×72, `img/system/*.png`×60, `img/pictures/*.png`×42, `img/sv_actors/*.png`×40, `blob:`×27, `img/titles1/*.png`×7, `img/faces/*.png`×6 (+5 more) — by core, plugin:VisuMZ_0_CoreEngine, lib:effekseer.min
- [ ] `HTMLImageElement.width [get]` — **599k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core, pixi(pixi), via core

### Image

- [ ] `global Image [get]` — **486** — all — by core, plugin:VisuMZ_0_CoreEngine
- [ ] `new Image` — **486** — all — by core, plugin:VisuMZ_0_CoreEngine

### ReadableStream

- [ ] `ReadableStream.getReader` — **40** — mz-visu — by core

### Response

- [ ] `Response.body [get]` — **40** — mz-visu — by core
- [ ] `Response.ok [get]` — **40** — mz-visu — by core

### TextDecoder

- [ ] `global TextDecoder [get]` — **13** — mz-visu — by lib:vorbisdecoder, lib:effekseer.min
- [ ] `new TextDecoder` — **6** — mz-visu — `"utf8"`×4, `"utf-16le"`×2 — by lib:effekseer.min, lib:vorbisdecoder
- [ ] `TextDecoder.decode` — **764** — mz-visu — `Uint8Array`×764 — by lib:effekseer.min, via core

### URL

- [ ] `global URL [get]` — **110k** — all — by pixi(pixi), core
- [ ] `URL.createObjectURL` — **27** — mv-chasm/nwjs — `Blob type=""`×27 — by core
- [ ] `URL.revokeObjectURL` — **27** — mv-chasm/nwjs — `s`×27 — by core

### Window

- [ ] `Window.atob` — **2** — mz-visu — `s`×2 — by lib:vorbisdecoder
- [ ] `Window.fetch` — **40** — mz-visu — `audio/se/*.ogg {credentials}`×22, `audio/bgm/*.ogg {credentials}`×14, `audio/bgs/*.ogg {credentials}`×2, `audio/me/*.ogg {credentials}`×2 — by core

### XMLHttpRequest

- [ ] `global XMLHttpRequest [get]` — **416** — all — by core, lib:effekseer.min, via core
- [ ] `new XMLHttpRequest` — **412** — all — by core, lib:effekseer.min, via core
- [ ] `XMLHttpRequest.open` — **412** — all — `GET data/*.json`×209, `GET audio/se/*.rpgmvo`×106, `GET audio/bgm/*.rpgmvo`×20, `GET audio/se/*.ogg`×18, `GET audio/bgm/*.ogg`×14, `GET img/system/*.rpgmvp`×11, `GET img/tilesets/*.rpgmvp`×7, `GET js/plugins/*.js`×6 (+12 more) — by core, lib:effekseer.min, via core
- [ ] `XMLHttpRequest.overrideMimeType` — **215** — all — `"application/json"`×209, `"text/javascript"`×6 — by core
- [ ] `XMLHttpRequest.response [get]` — **192** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core, lib:effekseer.min
- [ ] `XMLHttpRequest.responseText [get]` — **209** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core
- [ ] `XMLHttpRequest.responseType [set]` — **195** — all — `"arraybuffer"`×195 — by core, lib:effekseer.min, via core
- [ ] `XMLHttpRequest.send` — **412** — all — `null`×4 — by core, lib:effekseer.min, via core
- [ ] `XMLHttpRequest.status [get]` — **400** — all — by core

### XMLHttpRequestEventTarget

- [ ] `XMLHttpRequestEventTarget.onerror [set]` — **404** — all — `XMLHttpRequest:fn`×404 — by core, lib:effekseer.min, via core
- [ ] `XMLHttpRequestEventTarget.onload [set]` — **406** — all — `XMLHttpRequest:fn`×406 — by core, lib:effekseer.min, via core

## 8. Storage

### IDBCursor

- [ ] `IDBCursor.continue` — **98** — mz-visu/browser — by lib:localforage.min
- [ ] `IDBCursor.key [get]` — **98** — mz-visu/browser — by lib:localforage.min

### IDBDatabase

- [ ] `IDBDatabase.close` — **2** — mz-visu — by lib:localforage.min
- [ ] `IDBDatabase.createObjectStore` — **4** — mz-visu — `s`×4 — by lib:localforage.min
- [ ] `IDBDatabase.objectStoreNames [get]` — **2** — mz-visu — by lib:localforage.min
- [ ] `IDBDatabase.transaction` — **145** — mz-visu — `s,s`×145 — by lib:localforage.min
- [ ] `IDBDatabase.version [get]` — **6** — mz-visu — by lib:localforage.min

### IDBFactory

- [ ] `IDBFactory.open` — **4** — mz-visu — `s`×2, `s,i`×2 — by lib:localforage.min

### IDBKeyRange

- [ ] `global IDBKeyRange [get]` — **2** — mz-visu — by lib:localforage.min

### IDBObjectStore

- [ ] `IDBObjectStore.delete` — **35** — mz-visu/browser — `s`×35 — by lib:localforage.min
- [ ] `IDBObjectStore.get` — **3** — mz-visu/browser — `s`×3 — by lib:localforage.min
- [ ] `IDBObjectStore.openCursor` — **37** — mz-visu — by lib:localforage.min
- [ ] `IDBObjectStore.put` — **70** — mz-visu/browser — `s,s`×70 — by lib:localforage.min

### IDBOpenDBRequest

- [ ] `IDBOpenDBRequest.onupgradeneeded [set]` — **2** — mz-visu — `IDBOpenDBRequest:fn`×2 — by lib:localforage.min

### IDBRequest

- [ ] `IDBRequest.onerror [set]` — **44** — mz-visu — `IDBRequest:fn`×40, `IDBOpenDBRequest:fn`×4 — by lib:localforage.min
- [ ] `IDBRequest.onsuccess [set]` — **44** — mz-visu — `IDBRequest:fn`×40, `IDBOpenDBRequest:fn`×4 — by lib:localforage.min
- [ ] `IDBRequest.result [get]` — **144** — mz-visu — by lib:localforage.min

### IDBTransaction

- [ ] `IDBTransaction.objectStore` — **145** — mz-visu — `s`×145 — by lib:localforage.min
- [ ] `IDBTransaction.onabort [set]` — **105** — mz-visu/browser — `IDBTransaction:fn`×105 — by lib:localforage.min
- [ ] `IDBTransaction.oncomplete [set]` — **105** — mz-visu/browser — `IDBTransaction:fn`×105 — by lib:localforage.min
- [ ] `IDBTransaction.onerror [set]` — **105** — mz-visu/browser — `IDBTransaction:fn`×105 — by lib:localforage.min

### IDBVersionChangeEvent

- [ ] `IDBVersionChangeEvent.oldVersion [get]` — **2** — mz-visu — by lib:localforage.min

### Storage

- [ ] `Storage.getItem` — **143** — mv-chasm/browser, mv-chasm2/browser, mv-yep/browser — `RPG VisuStella MZ Global`×87, `RPG VisuStella MZ File#`×50, `RPG Global`×4, `RPG Fileundefined`×1, `RPG VisuStella MZ Config`×1 — by core
- [ ] `Storage.setItem` — **3** — mv-yep/browser — `RPG VisuStella MZ Config (432 chars)`×1, `RPG VisuStella MZ File# (60060 chars)`×1, `RPG VisuStella MZ Global (248 chars)`×1 — by core

### Window

- [ ] `Window.indexedDB [get]` — **8** — mz-visu — by lib:localforage.min, core
- [ ] `Window.localStorage [get]` — **152** — mv-chasm/browser, mv-chasm2/browser, mv-yep/browser, mz-visu — by core, lib:localforage.min

## 9. Input

### Gamepad

- [ ] `Gamepad.axes [get]` — **16k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core, plugin:VisuMZ_0_CoreEngine
- [ ] `Gamepad.buttons [get]` — **18k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core, plugin:VisuMZ_0_CoreEngine
- [ ] `Gamepad.connected [get]` — **15k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core
- [ ] `Gamepad.id [get]` — **20k** — mz-visu — by plugin:VisuMZ_0_CoreEngine
- [ ] `Gamepad.index [get]` — **31k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core

### GamepadButton

- [ ] `GamepadButton.pressed [get]` — **296k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core, plugin:VisuMZ_0_CoreEngine

### KeyboardEvent

- [ ] `KeyboardEvent.altKey [get]` — **6258** — all — by core, plugin:YEP_CoreEngine, plugin:VisuMZ_0_CoreEngine
- [ ] `KeyboardEvent.charCode [get]` — **117** — mz-visu — by plugin:VisuMZ_0_CoreEngine
- [ ] `KeyboardEvent.ctrlKey [get]` — **6258** — all — by core, plugin:YEP_CoreEngine, plugin:VisuMZ_0_CoreEngine
- [ ] `KeyboardEvent.keyCode [get]` — **20k** — all — by core, pixi(pixi), plugin:VisuMZ_0_CoreEngine, plugin:YEP_CoreEngine

### MouseEvent

- [ ] `global MouseEvent [get]` — **208** — all — by pixi(pixi)
- [ ] `MouseEvent.button [get]` — **536** — all — by pixi(pixi), core
- [ ] `MouseEvent.buttons [get]` — **208** — all — by pixi(pixi)
- [ ] `MouseEvent.clientX [get]` — **1274** — all — by pixi(pixi)
- [ ] `MouseEvent.clientY [get]` — **1274** — all — by pixi(pixi)
- [ ] `MouseEvent.pageX [get]` — **278** — all — by core, plugin:YEP_BattleEngineCore, plugin:YEP_QuestJournal
- [ ] `MouseEvent.pageY [get]` — **278** — all — by core, plugin:YEP_BattleEngineCore, plugin:YEP_QuestJournal

### Navigator

- [ ] `Navigator.getGamepads` — **77k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — by core

### PointerEvent

- [ ] `global PointerEvent [get]` — **216** — all — by pixi(pixi), via core
- [ ] `PointerEvent.height [get]` — **208** — all — by pixi(pixi)
- [ ] `PointerEvent.isPrimary [get]` — **208** — all — by pixi(pixi)
- [ ] `PointerEvent.pointerId [get]` — **208** — all — by pixi(pixi)
- [ ] `PointerEvent.pointerType [get]` — **2314** — all — by pixi(pixi)
- [ ] `PointerEvent.pressure [get]` — **208** — all — by pixi(pixi)
- [ ] `PointerEvent.tangentialPressure [get]` — **208** — all — by pixi(pixi)
- [ ] `PointerEvent.tiltX [get]` — **208** — all — by pixi(pixi)
- [ ] `PointerEvent.tiltY [get]` — **208** — all — by pixi(pixi)
- [ ] `PointerEvent.twist [get]` — **208** — all — by pixi(pixi)
- [ ] `PointerEvent.width [get]` — **208** — all — by pixi(pixi)

### WheelEvent

- [ ] `WheelEvent.deltaX [get]` — **8** — all — by core
- [ ] `WheelEvent.deltaY [get]` — **8** — all — by core

## 10. Fonts

### Document

- [ ] `Document.fonts [get]` — **26** — all — by core

### FontFace

- [ ] `FontFace.load` — **4** — mz-visu — by core
- [ ] `global FontFace [get]` — **4** — mz-visu — by core
- [ ] `new FontFace` — **4** — mz-visu — `"rmmz-mainfont",url(fonts/*.woff)`×2, `"rmmz-numberfont",url(fonts/*.woff)`×2 — by core

### FontFaceSet

- [ ] `FontFaceSet.add` — **4** — mz-visu — `FontFace`×4 — by core
- [ ] `FontFaceSet.check` — **4** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep — `"10px "GameFont""`×4 — by core
- [ ] `FontFaceSet.ready [get]` — **14** — all — by core

## 11. NW.js / Node shim

### node:fs

- [ ] `node:fs.existsSync` — **1977** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — by core
- [ ] `node:fs.existsSync()` — **1977** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — `path:www/save/*.rpgsave`×1619, `path:save/*.rpgsave`×138, `path:save/*.rmmzsave_`×96, `path:save/*.rmmzsave`×53, `path:save`×51, `path:www/save`×18, `path:www/save/*.bak`×2 — by core
- [ ] `node:fs.mkdirSync` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by core
- [ ] `node:fs.mkdirSync()` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — `path:www/save`×2, `path:save`×1 — by core
- [ ] `node:fs.readdirSync` — **4** — mv-chasm/nwjs, mv-chasm2/nwjs — by plugin:Bitmap Fonts
- [ ] `node:fs.readdirSync()` — **4** — mv-chasm/nwjs, mv-chasm2/nwjs — `path:www/fonts/Bitmap Fonts`×2, `path:www/fonts/GameFont`×2 — by plugin:Bitmap Fonts
- [ ] `node:fs.readFileSync` — **85** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — by core, plugin:Bitmap Fonts
- [ ] `node:fs.readFileSync()` — **85** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — `path:www/save/*.rpgsave,{encoding=utf8}`×73, `path:www/fonts/*.json,s`×6, `path:save/*.rpgsave,{encoding=utf8}`×3, `path:save/*.rmmzsave,{encoding=utf8}`×3 — by core, plugin:Bitmap Fonts
- [ ] `node:fs.renameSync` — **45** — mz-visu/nwjs — by core
- [ ] `node:fs.renameSync()` — **45** — mz-visu/nwjs — `path:save/*.rmmzsave,path:save/*.rmmzsave_`×45 — by core
- [ ] `node:fs.statSync` — **2** — mv-chasm/nwjs, mv-chasm2/nwjs — by plugin:Bitmap Fonts
- [ ] `node:fs.statSync()` — **2** — mv-chasm/nwjs, mv-chasm2/nwjs — `path:www/fonts/GameFont`×2 — by plugin:Bitmap Fonts
- [ ] `node:fs.unlinkSync` — **45** — mz-visu/nwjs — by core
- [ ] `node:fs.unlinkSync()` — **45** — mz-visu/nwjs — `path:save/*.rmmzsave_`×45 — by core
- [ ] `node:fs.writeFileSync` — **69** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — by core
- [ ] `node:fs.writeFileSync()` — **69** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — `path:save/*.rmmzsave,s`×48, `path:www/save/*.rpgsave,s`×18, `path:save/*.rpgsave,s`×3 — by core

### node:global

- [ ] `node:global.cancelAnimationFrame` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.cancelAnimationFrame [set]` — **15** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.global (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.mozCancelAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.mozCancelRequestAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.mozRequestAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.msCancelAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.msCancelRequestAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.msRequestAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.oCancelAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.oCancelRequestAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.oRequestAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.performance` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.performance (MISSING)` — **6** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.performance [set]` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.performance.now [set]` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.PIXI [set]` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.requestAnimationFrame` — **12** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.requestAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.requestAnimationFrame [set]` — **15** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.self (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.webkitCancelAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.webkitCancelRequestAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.webkitRequestAnimationFrame (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)
- [ ] `node:global.window (MISSING)` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by pixi(pixi)

### node:nw

- [ ] `node:nw.App` — **2212** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — by core
- [ ] `node:nw.App.argv` — **2212** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — by core
- [ ] `node:nw.App.argv.length` — **2212** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — by core
- [ ] `node:nw.gui.Window` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by core
- [ ] `node:nw.gui.Window.get` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by core
- [ ] `node:nw.gui.Window.get()` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by core
- [ ] `node:nw.Window` — **1** — mz-visu/nwjs — by core
- [ ] `node:nw.Window.get` — **1** — mz-visu/nwjs — by core
- [ ] `node:nw.Window.get()` — **1** — mz-visu/nwjs — by core

### node:path

- [ ] `node:path.basename` — **14** — mv-chasm/nwjs, mv-chasm2/nwjs — by plugin:Bitmap Fonts
- [ ] `node:path.basename()` — **14** — mv-chasm/nwjs, mv-chasm2/nwjs — `"GameFont",""`×2, `"Settings.json",".json"`×2, `"Temmie_Lettering03.json",".json"`×2, `"Temmie_Lettering03.png",".png"`×2, `s,".rpgmvp"`×2, `"Temmie_Lettering04.json",".json"`×2, `"Temmie_Lettering04.png",".png"`×2 — by plugin:Bitmap Fonts
- [ ] `node:path.dirname` — **1906** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — by core, plugin:Bitmap Fonts
- [ ] `node:path.dirname()` — **1906** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — `"/game/www/index.html"`×1661, `"/game/index.html"`×245 — by core, plugin:Bitmap Fonts
- [ ] `node:path.extname` — **14** — mv-chasm/nwjs, mv-chasm2/nwjs — by plugin:Bitmap Fonts
- [ ] `node:path.extname()` — **14** — mv-chasm/nwjs, mv-chasm2/nwjs — `"GameFont"`×2, `"Settings.json"`×2, `"Temmie_Lettering03.json"`×2, `"Temmie_Lettering03.png"`×2, `s`×2, `"Temmie_Lettering04.json"`×2, `"Temmie_Lettering04.png"`×2 — by plugin:Bitmap Fonts
- [ ] `node:path.join` — **1902** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — by core
- [ ] `node:path.join()` — **1902** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — `"/game/www","save/"`×1657, `"/game","save/"`×245 — by core

### node:process

- [ ] `node:process.argv` — **6** — mz-visu/nwjs — by lib:vorbisdecoder, lib:effekseer.min
- [ ] `node:process.argv.1` — **2** — mz-visu/nwjs — by lib:vorbisdecoder, lib:effekseer.min
- [ ] `node:process.argv.length` — **2** — mz-visu/nwjs — by lib:vorbisdecoder, lib:effekseer.min
- [ ] `node:process.argv.slice` — **2** — mz-visu/nwjs — by lib:vorbisdecoder, lib:effekseer.min
- [ ] `node:process.argv.slice()` — **2** — mz-visu/nwjs — `i`×2 — by lib:vorbisdecoder, lib:effekseer.min
- [ ] `node:process.hrtime` — **15k** — mz-visu/nwjs — by lib:effekseer.min, via core
- [ ] `node:process.hrtime()` — **15k** — mz-visu/nwjs — by lib:effekseer.min, via core
- [ ] `node:process.mainModule` — **1907** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — by core, plugin:Bitmap Fonts
- [ ] `node:process.mainModule.filename` — **1907** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — by core, plugin:Bitmap Fonts
- [ ] `node:process.on` — **4** — mz-visu/nwjs — by lib:vorbisdecoder, lib:effekseer.min
- [ ] `node:process.on()` — **4** — mz-visu/nwjs — `s,fn`×4 — by lib:vorbisdecoder, lib:effekseer.min
- [ ] `node:process.platform` — **3** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs — by core
- [ ] `node:process.versions` — **4** — mz-visu/nwjs — by lib:vorbisdecoder, lib:effekseer.min
- [ ] `node:process.versions.node` — **2** — mz-visu/nwjs — by lib:vorbisdecoder, lib:effekseer.min

### node:require

- [ ] `node:require()` — **3938** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep/nwjs, mz-visu/nwjs — `"fs"`×2029, `"path"`×1906, `"nw.gui"`×3 — by core, plugin:Bitmap Fonts

## 12. JS engine (Intl, locale, WebAssembly)

### js:Number

- [ ] `js:Number.prototype.toLocaleString` — **22k** — mv-chasm/nwjs, mv-chasm2/nwjs, mv-yep, mz-visu — `s,Object "en-US"`×18k, `s "en"`×4814 — by plugin:YEP_CoreEngine, plugin:VisuMZ_0_CoreEngine

### WebAssembly

- [ ] `global WebAssembly [get]` — **16** — mz-visu — by lib:vorbisdecoder, lib:effekseer.min
- [ ] `new WebAssembly.Memory` — **4** — mz-visu — `Object`×4 — by lib:vorbisdecoder, lib:effekseer.min
- [ ] `new WebAssembly.Table` — **4** — mz-visu — `Object`×4 — by lib:vorbisdecoder, lib:effekseer.min
- [ ] `WebAssembly.instantiate()` — **4** — mz-visu — `Uint8Array,Object`×4 — by lib:vorbisdecoder, lib:effekseer.min

## 13. Feature probes (property looked up but absent)

### cancelFullScreen

- [ ] `missing cancelFullScreen` — **8** — all — `document`×8 — by core

### fps

- [ ] `missing fps` — **6** — mv-chasm, mv-chasm2, mv-yep — `HTMLDivElement`×6 — by lib:fpsmeter, via core

### fullScreenElement

- [ ] `missing fullScreenElement` — **23** — all — `document`×23 — by core

### getContext

- [ ] `missing getContext` — **70** — mv-chasm/nwjs, mv-yep — `HTMLImageElement`×70 — by pixi(pixi), via core

### INT_SAMPLER_2D

- [ ] `missing INT_SAMPLER_2D` — **2** — mz-visu — `WebGLRenderingContext`×2 — by pixi(pixi), via core

### INT_SAMPLER_2D_ARRAY

- [ ] `missing INT_SAMPLER_2D_ARRAY` — **2** — mz-visu — `WebGLRenderingContext`×2 — by pixi(pixi), via core

### INT_SAMPLER_CUBE

- [ ] `missing INT_SAMPLER_CUBE` — **2** — mz-visu — `WebGLRenderingContext`×2 — by pixi(pixi), via core

### isCocoonJS

- [ ] `missing isCocoonJS` — **312** — mv-chasm, mv-chasm2, mv-yep — `Navigator`×312 — by pixi(pixi)

### mozCancelFullScreen

- [ ] `missing mozCancelFullScreen` — **8** — all — `document`×8 — by core

### mozFullScreen

- [ ] `missing mozFullScreen` — **23** — all — `document`×23 — by core

### mozRequestFullScreen

- [ ] `missing mozRequestFullScreen` — **8** — all — `HTMLBodyElement`×8 — by core

### msFullscreenElement

- [ ] `missing msFullscreenElement` — **6** — mv-chasm, mv-chasm2, mv-yep — `document`×6 — by core

### msPointerEnabled

- [ ] `missing msPointerEnabled` — **8** — all — `Navigator`×8 — by pixi(pixi), via core

### name

- [ ] `missing name` — **4** — mz-visu — `WebGLObject`×2, `WebGLTexture`×2 — by lib:effekseer.min, via core

### naturalHeight

- [ ] `missing naturalHeight` — **36k** — all — `HTMLCanvasElement`×36k — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine

### naturalWidth

- [ ] `missing naturalWidth` — **36k** — all — `HTMLCanvasElement`×36k — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine

### requestFullScreen

- [ ] `missing requestFullScreen` — **8** — all — `HTMLBodyElement`×8 — by core

### rotationAngle

- [ ] `missing rotationAngle` — **208** — all — `PointerEvent`×156, `(in / typeof / global identifier)`×52 — by pixi(pixi)

### SAMPLER_2D_ARRAY

- [ ] `missing SAMPLER_2D_ARRAY` — **2** — mz-visu — `WebGLRenderingContext`×2 — by pixi(pixi), via core

### src

- [ ] `missing src` — **13k** — mv-chasm, mv-chasm2, mv-yep — `HTMLCanvasElement`×13k — by pixi(pixi), via core

### then

- [ ] `missing then` — **267** — all — `AudioBuffer`×201, `Response`×40, `FontFaceSet`×14, `IDBDatabase`×8, `FontFace`×4 — by core, lib:localforage.min

### UNSIGNED_INT_SAMPLER_2D

- [ ] `missing UNSIGNED_INT_SAMPLER_2D` — **2** — mz-visu — `WebGLRenderingContext`×2 — by pixi(pixi), via core

### UNSIGNED_INT_SAMPLER_2D_ARRAY

- [ ] `missing UNSIGNED_INT_SAMPLER_2D_ARRAY` — **2** — mz-visu — `WebGLRenderingContext`×2 — by pixi(pixi), via core

### UNSIGNED_INT_SAMPLER_CUBE

- [ ] `missing UNSIGNED_INT_SAMPLER_CUBE` — **2** — mz-visu — `WebGLRenderingContext`×2 — by pixi(pixi), via core

### videoHeight

- [ ] `missing videoHeight` — **39k** — all — `HTMLCanvasElement`×39k, `HTMLImageElement`×173 — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine

### videoWidth

- [ ] `missing videoWidth` — **39k** — all — `HTMLCanvasElement`×39k, `HTMLImageElement`×173 — by pixi(pixi), via core, via plugin:VisuMZ_0_CoreEngine

## 14. Per-frame load (input for the Phase 1 performance gate)

Averages per frame (max in brackets), per run and phase. `px up` = texture pixels uploaded per frame.

| run | phase | frames | ms/frame (SwiftShader) | GL calls | draws | tex uploads | px up | buffer bytes | 2D calls | fillText | XHR |
|---|---|---|---|---|---|---|---|---|---|---|---|
| mv-chasm/browser | misc | 77 | 100.5 | 10 [782] | 0 [0] | 0 [1] | 0 [1] | 961 [74k] | 0 [13] | 0 [0] | 0 [3] |
| mv-chasm/browser | map-idle | 177 | 101.0 | 0 [0] | 0 [0] | 0 [0] | 0 [0] | 0 [0] | 0 [0] | 0 [0] | 0 [0] |
| mv-chasm/nwjs | boot | 218 | 16.7 | 12 [782] | 1 [1] | 0 [2] | 2336 [509k] | 438 [74k] | 0 [12] | 0 [0] | 0 [24] |
| mv-chasm/nwjs | title | 465 | 18.1 | 29 [194] | 2 [6] | 0 [5] | 5959 [2.1M] | 249 [704] | 1 [485] | 0 [0] | 0 [5] |
| mv-chasm/nwjs | map-keyboard | 3653 | 16.7 | 116 [172] | 4 [6] | 0 [3] | 1499 [286k] | 292 [912] | 0 [65] | 0 [0] | 0 [1] |
| mv-chasm/nwjs | map-gamepad | 2996 | 16.8 | 160 [384] | 7 [9] | 0 [29] | 15k [28.7M] | 705 [182k] | 0 [508] | 0 [0] | 0 [4] |
| mv-chasm/nwjs | menu-keyboard | 1215 | 16.7 | 166 [202] | 7 [8] | 0 [2] | 1790 [286k] | 667 [181k] | 0 [61] | 0 [0] | 0 [2] |
| mv-chasm/nwjs | mouse-touch | 393 | 16.7 | 165 [165] | 7 [7] | 0 [0] | 0 [0] | 352 [352] | 0 [0] | 0 [0] | 0 [0] |
| mv-chasm/nwjs | effects | 1044 | 18.0 | 172 [216] | 8 [9] | 0 [3] | 2713 [509k] | 3934 [186k] | 0 [61] | 0 [0] | 0 [3] |
| mv-chasm/nwjs | audio | 241 | 16.7 | 165 [173] | 7 [7] | 0 [0] | 0 [0] | 1103 [181k] | 0 [0] | 0 [0] | 0 [2] |
| mv-chasm/nwjs | scenes | 2900 | 19.4 | 99 [544] | 5 [14] | 0 [19] | 11k [6.7M] | 1452 [181k] | 3 [870] | 0 [0] | 0 [1] |
| mv-chasm/nwjs | save-load | 274 | 17.3 | 165 [212] | 7 [8] | 0 [2] | 1895 [519k] | 1017 [181k] | 2 [508] | 0 [0] | 0 [1] |
| mv-chasm/nwjs | battle | 125 | 16.8 | 165 [165] | 7 [7] | 0 [0] | 0 [0] | 352 [352] | 0 [0] | 0 [0] | 0 [0] |
| mv-chasm/nwjs | video | 311 | 16.7 | 165 [192] | 7 [8] | 0 [1] | 176 [55k] | 353 [416] | 0 [0] | 0 [0] | 0 [1] |
| mv-chasm/nwjs | misc | 277 | 29.0 | 180 [188] | 8 [8] | 0 [0] | 0 [0] | 1069 [181k] | 0 [1] | 0 [0] | 0 [0] |
| mv-chasm/nwjs | map-idle | 825 | 20.4 | 174 [202] | 8 [8] | 0 [2] | 12k [286k] | 706 [181k] | 0 [61] | 0 [0] | 0 [1] |
| mv-chasm2/browser | misc | 76 | 102.9 | 10 [782] | 0 [0] | 0 [1] | 0 [1] | 974 [74k] | 0 [13] | 0 [0] | 0 [2] |
| mv-chasm2/browser | map-idle | 173 | 103.7 | 0 [0] | 0 [0] | 0 [0] | 0 [0] | 0 [0] | 0 [0] | 0 [0] | 0 [0] |
| mv-chasm2/nwjs | boot | 212 | 17.2 | 59 [782] | 3 [3] | 0 [5] | 7597 [1.6M] | 1007 [74k] | 0 [62] | 0 [0] | 0 [14] |
| mv-chasm2/nwjs | title | 116 | 19.0 | 92 [194] | 5 [6] | 0 [3] | 5647 [519k] | 444 [704] | 5 [485] | 0 [0] | 0 [1] |
| mv-chasm2/nwjs | map-keyboard | 3589 | 17.1 | 78 [258] | 4 [9] | 0 [7] | 4505 [1.3M] | 510 [896] | 1 [485] | 0 [0] | 0 [1] |
| mv-chasm2/nwjs | map-gamepad | 2945 | 16.9 | 68 [244] | 3 [9] | 0 [7] | 4900 [1.3M] | 528 [896] | 2 [485] | 0 [0] | 0 [1] |
| mv-chasm2/nwjs | menu-keyboard | 1209 | 16.7 | 56 [221] | 3 [5] | 0 [7] | 1587 [1.3M] | 689 [848] | 0 [198] | 0 [0] | 0 [0] |
| mv-chasm2/nwjs | mouse-touch | 393 | 16.8 | 57 [221] | 3 [5] | 0 [7] | 4923 [1.3M] | 468 [848] | 1 [198] | 0 [0] | 0 [0] |
| mv-chasm2/nwjs | effects | 859 | 16.7 | 56 [221] | 3 [5] | 0 [7] | 1654 [1.3M] | 654 [848] | 0 [198] | 0 [0] | 0 [0] |
| mv-chasm2/nwjs | audio | 241 | 16.7 | 56 [56] | 3 [3] | 0 [0] | 0 [0] | 464 [464] | 0 [0] | 0 [0] | 0 [1] |
| mv-chasm2/nwjs | scenes | 3323 | 17.3 | 83 [507] | 5 [12] | 0 [19] | 8424 [2.6M] | 820 [2096] | 3 [870] | 0 [0] | 0 [1] |
| mv-chasm2/nwjs | save-load | 277 | 17.1 | 128 [172] | 5 [5] | 0 [2] | 1874 [519k] | 351 [352] | 2 [484] | 0 [0] | 0 [1] |
| mv-chasm2/nwjs | battle | 125 | 16.8 | 128 [170] | 5 [5] | 0 [0] | 0 [0] | 352 [352] | 0 [0] | 0 [0] | 0 [0] |
| mv-chasm2/nwjs | misc | 463 | 16.7 | 128 [132] | 5 [5] | 0 [0] | 0 [0] | 352 [352] | 0 [1] | 0 [0] | 0 [0] |
| mv-chasm2/nwjs | map-idle | 967 | 17.2 | 100 [258] | 5 [9] | 0 [4] | 6339 [1.0M] | 476 [896] | 2 [485] | 0 [0] | 0 [1] |
| mv-yep/browser | boot | 217 | 17.2 | 57 [782] | 3 [3] | 0 [6] | 10k [2.1M] | 984 [74k] | 0 [63] | 0 [8] | 0 [14] |
| mv-yep/browser | title | 117 | 18.8 | 110 [529] | 5 [8] | 0 [38] | 300k [34.6M] | 9283 [749k] | 3 [364] | 0 [2] | 0 [1] |
| mv-yep/browser | map-keyboard | 3515 | 17.4 | 120 [417] | 7 [12] | 0 [18] | 9651 [13.8M] | 11k [749k] | 8 [1147] | 2 [216] | 0 [1] |
| mv-yep/browser | map-gamepad | 3439 | 16.7 | 91 [357] | 7 [7] | 0 [16] | 3562 [4.0M] | 1899 [749k] | 3 [1110] | 1 [216] | 0 [1] |
| mv-yep/browser | menu-keyboard | 1208 | 16.8 | 98 [414] | 5 [12] | 0 [12] | 8760 [4.0M] | 3982 [749k] | 5 [1147] | 1 [220] | 0 [1] |
| mv-yep/browser | mouse-touch | 396 | 16.7 | 183 [189] | 9 [9] | 0 [0] | 0 [0] | 7692 [727k] | 0 [0] | 0 [0] | 0 [0] |
| mv-yep/browser | effects | 979 | 18.1 | 187 [233] | 9 [12] | 0 [2] | 603 [276k] | 9389 [754k] | 1 [945] | 0 [248] | 0 [0] |
| mv-yep/browser | audio | 237 | 17.0 | 153 [247] | 7 [8] | 0 [21] | 57k [12.8M] | 3514 [362k] | 6 [1044] | 1 [284] | 0 [2] |
| mv-yep/browser | scenes | 3088 | 16.7 | 97 [542] | 5 [15] | 0 [22] | 16k [10.6M] | 2569 [362k] | 5 [1148] | 1 [270] | 0 [1] |
| mv-yep/browser | save-load | 278 | 16.8 | 145 [225] | 6 [7] | 0 [2] | 1868 [519k] | 2850 [362k] | 1 [375] | 0 [4] | 0 [1] |
| mv-yep/browser | battle | 121 | 17.5 | 132 [301] | 6 [12] | 0 [11] | 38k [2.4M] | 2393 [3488] | 22 [1704] | 2 [118] | 0 [1] |
| mv-yep/browser | misc | 253 | 30.6 | 116 [124] | 6 [6] | 0 [2] | 97 [2048] | 3488 [3488] | 2 [7] | 0 [0] | 0 [0] |
| mv-yep/browser | map-idle | 565 | 32.5 | 143 [236] | 7 [8] | 0 [7] | 5225 [636k] | 3800 [4128] | 6 [412] | 1 [112] | 0 [0] |
| mv-yep/nwjs | boot | 212 | 17.4 | 58 [782] | 3 [3] | 0 [6] | 10k [2.1M] | 997 [74k] | 0 [63] | 0 [8] | 0 [14] |
| mv-yep/nwjs | title | 123 | 19.5 | 120 [529] | 6 [8] | 0 [38] | 286k [34.6M] | 9377 [749k] | 3 [364] | 0 [2] | 0 [1] |
| mv-yep/nwjs | map-keyboard | 3081 | 17.5 | 99 [402] | 7 [12] | 0 [31] | 9859 [17.8M] | 2731 [738k] | 9 [1147] | 2 [216] | 0 [1] |
| mv-yep/nwjs | map-gamepad | 3344 | 17.4 | 114 [338] | 7 [9] | 0 [20] | 7285 [12.6M] | 6163 [749k] | 3 [1110] | 1 [248] | 0 [1] |
| mv-yep/nwjs | menu-keyboard | 1202 | 16.9 | 146 [394] | 7 [11] | 0 [29] | 39k [17.6M] | 3879 [749k] | 6 [1147] | 1 [284] | 0 [1] |
| mv-yep/nwjs | mouse-touch | 393 | 16.7 | 141 [380] | 6 [11] | 0 [10] | 3394 [1.3M] | 1509 [2416] | 3 [1147] | 1 [216] | 0 [0] |
| mv-yep/nwjs | effects | 1009 | 16.7 | 78 [316] | 5 [7] | 0 [16] | 1802 [1.4M] | 1038 [2064] | 2 [978] | 0 [138] | 0 [0] |
| mv-yep/nwjs | audio | 241 | 16.7 | 92 [92] | 7 [7] | 0 [0] | 0 [0] | 2064 [2064] | 0 [0] | 0 [0] | 0 [2] |
| mv-yep/nwjs | scenes | 3221 | 16.8 | 96 [524] | 5 [13] | 0 [19] | 9040 [2.5M] | 2510 [362k] | 5 [1148] | 1 [270] | 0 [1] |
| mv-yep/nwjs | save-load | 280 | 17.4 | 144 [192] | 6 [7] | 0 [2] | 1854 [519k] | 2834 [362k] | 1 [375] | 0 [4] | 0 [1] |
| mv-yep/nwjs | battle | 122 | 17.8 | 133 [301] | 6 [12] | 0 [11] | 38k [2.4M] | 2420 [3488] | 22 [1704] | 2 [118] | 0 [1] |
| mv-yep/nwjs | misc | 249 | 31.1 | 117 [138] | 6 [6] | 0 [2] | 99 [2048] | 3488 [3488] | 2 [7] | 0 [0] | 0 [0] |
| mv-yep/nwjs | map-idle | 534 | 32.8 | 148 [240] | 7 [8] | 0 [7] | 5950 [636k] | 3852 [4128] | 8 [468] | 1 [128] | 0 [0] |
| mz-visu/browser | boot | 166 | 27.5 | 120 [1505] | 9 [11] | 0 [9] | 16k [2.4M] | 17k [2.1M] | 0 [76] | 0 [14] | 0 [14] |
| mz-visu/browser | title | 45 | 53.4 | 165 [945] | 9 [17] | 3 [99] | 1.1M [43.3M] | 25k [773k] | 7 [295] | 1 [56] | 0 [1] |
| mz-visu/browser | map-keyboard | 947 | 75.0 | 496 [1168] | 41 [56] | 0 [59] | 85k [6.5M] | 53k [779k] | 19 [1234] | 4 [272] | 0 [0] |
| mz-visu/browser | map-gamepad | 832 | 61.9 | 404 [1012] | 31 [56] | 1 [107] | 237k [44.9M] | 36k [787k] | 17 [816] | 3 [192] | 0 [1] |
| mz-visu/browser | menu-keyboard | 252 | 93.4 | 527 [1292] | 44 [68] | 8 [75] | 404k [24.7M] | 16k [320k] | 273 [2411] | 63 [500] | 0 [1] |
| mz-visu/browser | mouse-touch | 89 | 81.3 | 566 [821] | 52 [53] | 2 [75] | 285k [24.7M] | 20k [320k] | 30 [823] | 7 [192] | 0 [1] |
| mz-visu/browser | effects | 484 | 41.2 | 359 [510] | 23 [30] | 0 [4] | 5456 [276k] | 38k [325k] | 1 [90] | 0 [18] | 0 [1] |
| mz-visu/browser | audio | 123 | 32.9 | 340 [347] | 21 [21] | 0 [0] | 0 [0] | 31k [294k] | 0 [0] | 0 [0] | 0 [0] |
| mz-visu/browser | scenes | 959 | 78.7 | 372 [1075] | 34 [66] | 1 [75] | 321k [24.7M] | 14k [320k] | 30 [1884] | 6 [468] | 0 [1] |
| mz-visu/browser | save-load | 152 | 36.5 | 285 [749] | 16 [16] | 1 [75] | 169k [24.7M] | 31k [320k] | 1 [120] | 0 [16] | 0 [1] |
| mz-visu/browser | battle | 66 | 42.8 | 196 [621] | 14 [32] | 1 [31] | 110k [4.7M] | 17k [290k] | 98 [894] | 21 [192] | 0 [0] |
| mz-visu/browser | misc | 90 | 88.2 | 496 [530] | 42 [43] | 1 [14] | 3883 [75k] | 14k [15k] | 37 [864] | 8 [192] | 0 [0] |
| mz-visu/browser | map-idle | 177 | 110.0 | 506 [695] | 43 [43] | 0 [4] | 7005 [104k] | 15k [15k] | 17 [397] | 2 [46] | 0 [0] |
| mz-visu/nwjs | boot | 166 | 27.3 | 121 [1505] | 9 [11] | 0 [9] | 16k [2.4M] | 17k [2.1M] | 1 [98] | 0 [18] | 0 [14] |
| mz-visu/nwjs | title | 116 | 85.2 | 300 [1037] | 26 [32] | 1 [108] | 469k [44.9M] | 16k [780k] | 7 [355] | 1 [56] | 0 [1] |
| mz-visu/nwjs | map-keyboard | 1000 | 64.2 | 452 [1385] | 34 [69] | 2 [89] | 121k [27.8M] | 71k [735k] | 70 [2441] | 16 [504] | 0 [1] |
| mz-visu/nwjs | map-gamepad | 500 | 106.7 | 537 [1010] | 50 [54] | 1 [52] | 71k [3.2M] | 15k [21k] | 56 [1983] | 12 [404] | 0 [0] |
| mz-visu/nwjs | menu-keyboard | 611 | 43.2 | 403 [1375] | 24 [69] | 4 [89] | 331k [27.8M] | 59k [729k] | 83 [2441] | 19 [504] | 0 [1] |
| mz-visu/nwjs | mouse-touch | 89 | 78.1 | 595 [956] | 55 [56] | 1 [89] | 314k [27.8M] | 25k [722k] | 4 [348] | 1 [60] | 0 [1] |
| mz-visu/nwjs | effects | 460 | 43.7 | 399 [542] | 24 [32] | 0 [5] | 5140 [231k] | 66k [702k] | 1 [90] | 0 [18] | 0 [1] |
| mz-visu/nwjs | audio | 115 | 35.2 | 386 [559] | 23 [23] | 0 [0] | 0 [0] | 69k [672k] | 0 [0] | 0 [0] | 0 [0] |
| mz-visu/nwjs | scenes | 985 | 78.9 | 379 [1155] | 34 [67] | 1 [89] | 341k [27.8M] | 20k [722k] | 31 [2057] | 6 [498] | 0 [1] |
| mz-visu/nwjs | save-load | 151 | 41.0 | 322 [926] | 17 [17] | 1 [89] | 190k [27.8M] | 50k [722k] | 2 [318] | 0 [56] | 0 [1] |
| mz-visu/nwjs | battle | 66 | 46.4 | 216 [688] | 15 [38] | 1 [31] | 109k [4.7M] | 25k [654k] | 104 [894] | 22 [192] | 0 [0] |
| mz-visu/nwjs | misc | 90 | 91.2 | 544 [577] | 48 [49] | 1 [14] | 3610 [75k] | 14k [15k] | 33 [864] | 7 [192] | 0 [0] |
| mz-visu/nwjs | map-idle | 161 | 117.7 | 577 [769] | 52 [67] | 1 [9] | 31k [930k] | 15k [22k] | 18 [738] | 3 [126] | 0 [0] |

## 15. Files requested over HTTP (status, folder, extension)

**mv-chasm/browser:** `200 /*.html`×1, `200 fonts/*.css`×1, `200 fonts/*.ttf`×1, `200 img/system/*.png`×1, `200 js/*.js`×8, `200 js/libs/*.js`×6, `200 js/plugins/*.js`×9, `200 movies/*.webm`×1, `404 audio/bgs/*.ogg`×1, `404 audio/se/*.ogg`×1

- 404s (2): `audio/se/Appear.ogg`, `audio/bgs/Longer_Rumble_Loop.ogg`

**mv-chasm/nwjs:** `200 /*.html`×1, `200 Fonts/Bitmap Fonts/*.png`×2, `200 audio/bgm/*.rpgmvo`×2, `200 audio/bgs/*.rpgmvo`×1, `200 audio/se/*.rpgmvo`×102, `200 data/*.json`×27, `200 fonts/*.css`×1, `200 fonts/*.ttf`×1, `200 img/animations/*.rpgmvp`×1, `200 img/characters/*.rpgmvp`×1, `200 img/faces/*.rpgmvp`×2, `200 img/parallaxes/*.rpgmvp`×1, `200 img/pictures/*.rpgmvp`×3, `200 img/system/*.png`×2, `200 img/system/*.rpgmvp`×11, `200 img/tilesets/*.rpgmvp`×7, `200 img/titles1/*.rpgmvp`×1, `200 js/*.js`×8, `200 js/libs/*.js`×6, `200 js/plugins/*.js`×9, `200 movies/*.webm`×2
- wrong-case paths that only work on case-insensitive file systems (2): `Fonts/Bitmap Fonts/GameFont/Temmie_Lettering03.png`→`fonts/Bitmap Fonts/GameFont/Temmie_Lettering03.png`, `Fonts/Bitmap Fonts/GameFont/Temmie_Lettering04.png`→`fonts/Bitmap Fonts/GameFont/Temmie_Lettering04.png`
- NW.js fs operations: read×39, readdir×2, stat×1, exists×808, mkdir×1, write×5

**mv-chasm2/browser:** `200 /*.html`×1, `200 fonts/*.css`×1, `200 fonts/*.ttf`×1, `200 img/system/*.png`×1, `200 js/*.js`×8, `200 js/libs/*.js`×6, `200 js/plugins/*.js`×8, `404 audio/se/*.ogg`×1

- 404s (1): `audio/se/Blip_Select.ogg`

**mv-chasm2/nwjs:** `200 /*.html`×1, `200 Fonts/Bitmap Fonts/*.png`×2, `200 audio/bgm/*.rpgmvo`×18, `200 audio/se/*.rpgmvo`×4, `200 data/*.json`×42, `200 fonts/*.css`×1, `200 fonts/*.ttf`×1, `200 img/characters/*.png`×2, `200 img/parallaxes/*.png`×1, `200 img/system/*.png`×12, `200 js/*.js`×8, `200 js/libs/*.js`×6, `200 js/plugins/*.js`×8
- wrong-case paths that only work on case-insensitive file systems (2): `Fonts/Bitmap Fonts/GameFont/Temmie_Lettering03.png`→`fonts/Bitmap Fonts/GameFont/Temmie_Lettering03.png`, `Fonts/Bitmap Fonts/GameFont/Temmie_Lettering04.png`→`fonts/Bitmap Fonts/GameFont/Temmie_Lettering04.png`
- NW.js fs operations: read×42, readdir×2, stat×1, exists×831, mkdir×1, write×13

**mv-yep/browser:** `200 /*.html`×1, `200 audio/bgm/*.ogg`×6, `200 audio/bgs/*.ogg`×1, `200 audio/me/*.ogg`×1, `200 audio/se/*.ogg`×7, `200 data/*.json`×34, `200 fonts/*.css`×1, `200 fonts/*.ttf`×1, `200 img/characters/*.png`×13, `200 img/faces/*.png`×1, `200 img/pictures/*.png`×1, `200 img/sv_actors/*.png`×4, `200 img/sv_enemies/*.png`×1, `200 img/system/*.png`×12, `200 img/tilesets/*.png`×14, `200 img/titles1/*.png`×1, `200 js/*.js`×8, `200 js/libs/*.js`×6, `200 js/plugins/*.js`×39, `404 /*.txt`×18

- 404s (1): `patchnotes.txt`

**mv-yep/nwjs:** `200 /*.html`×1, `200 audio/bgm/*.ogg`×8, `200 audio/bgs/*.ogg`×1, `200 audio/me/*.ogg`×1, `200 audio/se/*.ogg`×9, `200 data/*.json`×35, `200 fonts/*.css`×1, `200 fonts/*.ttf`×1, `200 img/characters/*.png`×12, `200 img/faces/*.png`×1, `200 img/sv_actors/*.png`×4, `200 img/sv_enemies/*.png`×1, `200 img/system/*.png`×12, `200 img/tilesets/*.png`×14, `200 img/titles1/*.png`×1, `200 js/*.js`×8, `200 js/libs/*.js`×6, `200 js/plugins/*.js`×39
- NW.js fs operations: read×4, exists×141, mkdir×1, write×3

**mz-visu/browser:** `200 /*.html`×1, `200 audio/bgm/*.ogg`×9, `200 audio/bgs/*.ogg`×1, `200 audio/me/*.ogg`×1, `200 audio/se/*.ogg`×11, `200 css/*.css`×1, `200 data/*.json`×35, `200 effects/*.efkefc`×1, `200 effects/Texture/*.png`×1, `200 fonts/*.woff`×2, `200 img/characters/*.png`×13, `200 img/faces/*.png`×2, `200 img/pictures/*.png`×26, `200 img/sv_actors/*.png`×16, `200 img/sv_enemies/*.png`×1, `200 img/system/*.png`×10, `200 img/tilesets/*.png`×14, `200 img/titles1/*.png`×3, `200 js/*.js`×9, `200 js/libs/*.js`×6, `200 js/libs/*.wasm`×1, `200 js/plugins/*.js`×10

**mz-visu/nwjs:** `200 /*.html`×1, `200 audio/bgm/*.ogg`×5, `200 audio/bgs/*.ogg`×1, `200 audio/me/*.ogg`×1, `200 audio/se/*.ogg`×11, `200 css/*.css`×1, `200 data/*.json`×36, `200 effects/*.efkefc`×1, `200 effects/Texture/*.png`×1, `200 fonts/*.woff`×2, `200 img/characters/*.png`×11, `200 img/faces/*.png`×2, `200 img/pictures/*.png`×15, `200 img/sv_actors/*.png`×16, `200 img/sv_enemies/*.png`×1, `200 img/system/*.png`×10, `200 img/tilesets/*.png`×8, `200 img/titles1/*.png`×2, `200 js/*.js`×9, `200 js/libs/*.js`×6, `200 js/libs/*.wasm`×1, `200 js/plugins/*.js`×10
- NW.js fs operations: read×4, exists×197, rename×45, write×48, unlink×45

## 16. GLSL shaders

Unique shader sources per run are saved next to each trace (`shaders.txt`); they must compile with the PS4 runtime shader compiler.

- mv-chasm/browser: 28 unique sources
- mv-chasm/nwjs: 31 unique sources
- mv-chasm2/browser: 28 unique sources
- mv-chasm2/nwjs: 31 unique sources
- mv-yep/browser: 31 unique sources
- mv-yep/nwjs: 31 unique sources
- mz-visu/browser: 39 unique sources
- mz-visu/nwjs: 39 unique sources

## 17. Errors seen by the page during tracing

- mv-chasm/browser:
  - [boot] console.error: ReferenceError: require is not defined     at BitmapFontManager.loadAllBitmapFonts (http://127.0.0.1:35047/js/plugins/Bitmap%20Fonts.js:34:2251)     at Scene_Boot.initialize (http://127 
  - [video] unhandledrejection: The play() request was interrupted by a new load request. https://goo.gl/LdLk22 
- mv-chasm/nwjs:
  - [map-keyboard] unhandledrejection: The play() request was interrupted by a new load request. https://goo.gl/LdLk22 
- mv-chasm2/browser:
  - [boot] console.error: ReferenceError: require is not defined     at BitmapFontManager.loadAllBitmapFonts (http://127.0.0.1:45631/js/plugins/Bitmap%20Fonts.js:34:2251)     at Scene_Boot.initialize (http://127 
- mv-chasm2/nwjs: none
- mv-yep/browser: none
- mv-yep/nwjs: none
- mz-visu/browser: none
- mz-visu/nwjs: none

## 18. Static scan (code paths a short play session may not reach)

### mv-chasm — Escaped Chasm (MV 1.6.1, encrypted): MV 1.6.1, PIXI 4.5.4

- JS bytes: libs 1.4M, core 977k, plugins 178k, other 4101
- libs: js/libs/fpsmeter.js (7571), js/libs/iphone-inline-video.browser.js (3666), js/libs/lz-string.js (6702), js/libs/pixi-picture.js (23k), js/libs/pixi-tilemap.js (44k), js/libs/pixi.js v4.5.4 (1.3M)
- WebAssembly: no .wasm files
- plugins (8 on / 8): TitleCommandPosition, MadeWithMv, Misc_DeactivateZspeedup, YEP_CoreEngine, Bitmap Fonts, YEP_MessageCore, PlayMsgWndCharSE, AdjustLineHeight
- encryption: {"hasEncryptedImages":true,"hasEncryptedAudio":true,"hasKey":true}; package.json: {"main":"www/index.html","window":{"title":"","toolbar":false,"width":816,"height":624,"icon":"www/icon/icon.png"},"js-flags":"--expose-gc"}
- System.json: {"locale":"en_US","screenWidth":null,"screenHeight":null,"uiAreaWidth":null,"fallbackFonts":null,"mainFontFilename":null,"numberFontFilename":null,"fontSize":null,"windowOpacity":null}
- @font-face: fonts/gamefont.css: GameFont ← mplus-1m-regular.ttf
- assets: movies/*.webm 8 (62.6MB), audio/bgm/*.rpgmvo 11 (16.9MB), audio/se/*.rpgmvo 47 (3.8MB), audio/bgs/*.rpgmvo 3 (2.5MB), fonts/*.ttf 1 (1.5MB), js/libs/*.js 6 (1.4MB), data/*.json 54 (1.0MB), js/*.js 8 (982kB), img/tilesets/*.rpgmvp 24 (461kB), img/pictures/*.rpgmvp 30 (274kB), img/system/*.rpgmvp 13 (267kB), js/plugins/*.js 9 (178kB), icon/*.ico 1 (51kB), img/characters/*.rpgmvp 9 (41kB), img/animations/*.rpgmvp 6 (39kB), fonts/Bitmap Fonts/*.json 3 (36kB), img/system/*.png 2 (26kB), img/titles1/*.rpgmvp 1 (25kB), img/faces/*.rpgmvp 9 (11kB), img/parallaxes/*.rpgmvp 4 (11kB), fonts/Bitmap Fonts/*.rpgmvp 2 (6284B), fonts/Bitmap Fonts/*.png 2 (6252B), img/sv_actors/*.rpgmvp 2 (5835B), (root)/*.html 1 (1645B), icon/*.rpgmvp 1 (684B)
- **typeof X**: `call ✗`×96 (lib:pixi.js), `superClass ✗`×96 (lib:pixi.js), `touc ✗`×12 (lib:pixi.js), `Symbol`×9 (lib:iphone-inline-video.browser.js,lib:pixi.js), `window`×8 (lib:pixi.js), `even ✗`×8 (lib:pixi.js), `module ✗`×7 (lib:lz-string.js,lib:pixi.js), `global ✗`×5 (lib:pixi.js), `thi ✗`×5 (lib:pixi.js), `self`×4 (lib:pixi.js), `Symbo ✗`×4 (lib:pixi.js), `texture_ ✗`×2 (lib:pixi-tilemap.js), `exports ✗`×2 (lib:pixi.js), `fn ✗`×2 (lib:pixi.js), `name`×2 (lib:pixi.js), `cb ✗`×2 (lib:pixi.js), `windo ✗`×2 (lib:pixi.js), `xh ✗`×2 (lib:pixi.js), `inVal ✗`×2 (p:YEP_CoreEngine), `setTimeout`×1 (lib:pixi.js), `clearTimeout`×1 (lib:pixi.js), `defin ✗`×1 (lib:pixi.js), `qs ✗`×1 (lib:pixi.js), `resourc ✗`×1 (lib:pixi.js), `document`×1 (lib:pixi.js), `crossorigin ✗`×1 (lib:pixi.js), `valu ✗`×1 (lib:pixi.js), `clampMargin ✗`×1 (lib:pixi.js), `leftWidth ✗`×1 (lib:pixi.js), `rightWidth ✗`×1 (lib:pixi.js), `topHeight ✗`×1 (lib:pixi.js), `bottomHeight ✗`×1 (lib:pixi.js), `nw ✗`×1 (core), `Util ✗`×1 (core), `AudioContext`×1 (core), `webkitAudioContext ✗`×1 (core), `contex ✗`×1 (core), `this ✗`×1 (core)
- **window.X**: `location`×7 (lib:pixi.js), `document`×7 (lib:pixi.js), `URL`×4 (lib:pixi.js,core), `innerWidth`×4 (p:Community_Basic,p:YEP_CoreEngine,core), `innerHeight`×4 (p:Community_Basic,p:YEP_CoreEngine,core), `_openness ✗`×4 (core), `console`×3 (lib:pixi.js), `navigator`×3 (lib:pixi.js,core), `PointerEvent`×2 (lib:pixi.js), `ArrayBuffer`×2 (lib:pixi.js), `Float32Array`×2 (lib:pixi.js), `Uint32Array`×2 (lib:pixi.js), `Uint16Array`×2 (lib:pixi.js), `moveBy`×2 (p:Community_Basic,p:YEP_CoreEngine), `resizeBy`×2 (p:Community_Basic,p:YEP_CoreEngine), `alert`×2 (core), `event`×1 (lib:fpsmeter.js), `XDomainRequest ✗`×1 (lib:pixi.js), `Image`×1 (lib:pixi.js), `Audio`×1 (lib:pixi.js), `DOMParser`×1 (lib:pixi.js), `webkitURL`×1 (lib:pixi.js), `Blob`×1 (lib:pixi.js), `panda ✗`×1 (lib:pixi.js), `devicePixelRatio`×1 (lib:pixi.js), `WebGLRenderingContext`×1 (lib:pixi.js), `onload`×1 (core), `focus`×1 (p:YEP_CoreEngine), `cordova ✗`×1 (core), `close`×1 (core)
- **document.X**: `createElement`×51 (lib:fpsmeter.js,lib:pixi-tilemap.js,lib:pixi.js,core), `addEventListener`×26 (lib:pixi.js,core), `body`×16 (lib:fpsmeter.js,lib:pixi.js,core), `removeEventListener`×4 (lib:pixi.js), `getElementsByTagName`×3 (core), `fonts`×3 (core), `title`×2 (p:MadeWithMv,core), `fullScreenElement`×2 (core), `cancelFullScreen`×2 (core), `mozCancelFullScreen`×2 (core), `webkitCancelFullScreen`×2 (core), `msExitFullscreen`×2 (core), `visibilityState`×2 (core), `head`×1 (lib:iphone-inline-video.browser.js), `createTextNode`×1 (core), `mozFullScreen`×1 (core), `webkitFullscreenElement`×1 (core), `msFullscreenElement`×1 (core)
- **navigator.X**: `isCocoonJS`×7 (lib:pixi.js), `userAgent`×6 (lib:iphone-inline-video.browser.js,lib:pixi.js,core), `platform`×3 (lib:iphone-inline-video.browser.js,lib:pixi.js), `msPointerEnabled`×2 (lib:pixi.js), `getGamepads`×2 (core), `standalone`×1 (core)
- **new X()**: `TypeError`×148 (lib:pixi.js), `Error`×74 (lib:pixi.js,p:Bitmap Fonts,p:MadeWithMv,p:YEP_CoreEngine,…), `ReferenceError`×50 (lib:pixi.js), `Float32Array`×46 (lib:pixi-picture.js,lib:pixi-tilemap.js,lib:pixi.js,core), `Array`×16 (lib:lz-string.js,lib:pixi.js), `Uint8Array`×13 (lib:lz-string.js,lib:pixi-picture.js,lib:pixi-tilemap.js,lib:pixi.js,…), `Image`×11 (lib:pixi.js,core), `Uint16Array`×8 (lib:pixi-tilemap.js,lib:pixi.js), `XMLHttpRequest`×8 (lib:pixi.js,core), `ArrayBuffer`×3 (lib:pixi-tilemap.js,lib:pixi.js), `Uint32Array`×3 (lib:pixi-tilemap.js,lib:pixi.js), `Int32Array`×3 (lib:pixi.js), `Node`×3 (lib:pixi.js), `Event`×2 (lib:iphone-inline-video.browser.js), `Function`×2 (lib:pixi.js), `RegExp`×2 (lib:pixi.js), `RangeError`×2 (lib:pixi.js), `Audio`×2 (lib:pixi.js,core), `String`×1 (lib:pixi.js), `DOMParser`×1 (lib:pixi.js), `TextMetrics`×1 (lib:pixi.js), `Date`×1 (lib:pixi.js), `AudioContext`×1 (core), `DataView`×1 (core), `Blob`×1 (core)
- **WebGL direct**: `gl.getExtension(`×14 (lib:pixi.js), `gl.texParameteri(`×9 (lib:pixi.js), `gl.activeTexture(`×7 (lib:pixi.js), `gl.bindTexture(`×7 (lib:pixi.js), `gl.texSubImage2D(`×5 (lib:pixi-picture.js,lib:pixi-tilemap.js,lib:pixi.js), `gl.getParameter(`×5 (lib:pixi.js), `gl.disable(`×5 (lib:pixi.js), `gl.enable(`×5 (lib:pixi.js), `gl.drawArrays(`×4 (lib:pixi-tilemap.js,lib:pixi.js), `gl.pixelStorei(`×4 (lib:pixi-tilemap.js,lib:pixi.js), `gl.deleteBuffer(`×4 (lib:pixi.js), `gl.getProgramParameter(`×4 (lib:pixi.js), `gl.readPixels(`×3 (lib:pixi-picture.js,lib:pixi.js), `gl.drawElements(`×3 (lib:pixi-tilemap.js,lib:pixi.js), `gl.texImage2D(`×3 (lib:pixi.js), `getContext('webgl'`×3 (lib:pixi.js,core), `getContext('experimental-webgl'`×3 (lib:pixi.js,core), `gl.getProgramInfoLog(`×3 (lib:pixi.js), `gl.colorMask(`×3 (lib:pixi.js), `gl.stencilOp(`×3 (lib:pixi.js), `gl.bindRenderbuffer(`×2 (lib:pixi.js), `gl.renderbufferStorage(`×2 (lib:pixi.js), `gl.clear(`×2 (lib:pixi.js), `gl.bindFramebuffer(`×2 (lib:pixi.js), `gl.useProgram(`×2 (lib:pixi.js), `gl.deleteProgram(`×2 (lib:pixi.js), `gl.vertexAttribPointer(`×2 (lib:pixi.js), `gl.enableVertexAttribArray(`×2 (lib:pixi.js), `gl.disableVertexAttribArray(`×2 (lib:pixi.js), `gl.attachShader(`×2 (lib:pixi.js), `gl.getError(`×2 (lib:pixi.js), `gl.deleteShader(`×2 (lib:pixi.js), `gl.createShader(`×2 (lib:pixi.js), `gl.shaderSource(`×2 (lib:pixi.js), `gl.compileShader(`×2 (lib:pixi.js), `gl.getShaderParameter(`×2 (lib:pixi.js), `gl.isContextLost(`×2 (lib:pixi.js), `gl.scissor(`×2 (lib:pixi.js), `gl.stencilFunc(`×2 (lib:pixi.js), `gl.getContextAttributes(`×2 (lib:pixi.js), `gl.copyTexSubImage2D(`×1 (lib:pixi-picture.js), `gl.createBuffer(`×1 (lib:pixi.js), `gl.bufferSubData(`×1 (lib:pixi.js), `gl.bufferData(`×1 (lib:pixi.js), `gl.bindBuffer(`×1 (lib:pixi.js), `gl.createFramebuffer(`×1 (lib:pixi.js), `gl.framebufferTexture2D(`×1 (lib:pixi.js), `gl.createRenderbuffer(`×1 (lib:pixi.js), `gl.framebufferRenderbuffer(`×1 (lib:pixi.js), `gl.clearColor(`×1 (lib:pixi.js), `gl.deleteFramebuffer(`×1 (lib:pixi.js), `gl.createTexture(`×1 (lib:pixi.js), `gl.generateMipmap(`×1 (lib:pixi.js), `gl.deleteTexture(`×1 (lib:pixi.js), `gl.createProgram(`×1 (lib:pixi.js), `gl.bindAttribLocation(`×1 (lib:pixi.js), `gl.linkProgram(`×1 (lib:pixi.js), `gl.getShaderInfoLog(`×1 (lib:pixi.js), `gl.getActiveAttrib(`×1 (lib:pixi.js), `gl.getAttribLocation(`×1 (lib:pixi.js) … +8
- **require()**: `../../core`×16 (lib:pixi.js), `../core`×14 (lib:pixi.js), `path`×13 (lib:pixi.js,p:Bitmap Fonts,core), `pixi-gl-core`×12 (lib:pixi.js), `../../const`×12 (lib:pixi.js), `fs`×11 (p:Bitmap Fonts,core), `../math`×10 (lib:pixi.js), `../utils`×10 (lib:pixi.js), `../const`×10 (lib:pixi.js), `../settings`×8 (lib:pixi.js), `nw.gui`×8 (p:YEP_CoreEngine,core), `eventemitter3`×7 (lib:pixi.js), `../../../const`×7 (lib:pixi.js), `../../utils`×6 (lib:pixi.js), `../../../utils`×6 (lib:pixi.js), `../../../math`×5 (lib:pixi.js), `resource-loader`×5 (lib:pixi.js), `./buildLine`×4 (lib:pixi.js), `./mapType`×3 (lib:pixi.js), `ismobilejs`×3 (lib:pixi.js), `./settings`×3 (lib:pixi.js), `../display/Container`×3 (lib:pixi.js), `../textures/Texture`×3 (lib:pixi.js), `../../settings`×3 (lib:pixi.js), `../../../settings`×3 (lib:pixi.js), `./WebGLManager`×3 (lib:pixi.js), `bit-twiddle`×3 (lib:pixi.js), `./BaseTexture`×3 (lib:pixi.js), `./Mesh`×3 (lib:pixi.js), `./GLTexture`×2 (lib:pixi.js), `./setVertexAttribArrays`×2 (lib:pixi.js), `./mapSize`×2 (lib:pixi.js), `./defaultValue`×2 (lib:pixi.js), `mini-signals`×2 (lib:pixi.js), `parse-uri`×2 (lib:pixi.js), `./async`×2 (lib:pixi.js), `./Resource`×2 (lib:pixi.js), `./accessibleTarget`×2 (lib:pixi.js), `./autoDetectRenderer`×2 (lib:pixi.js), `./display/Container`×2 (lib:pixi.js), `./ticker`×2 (lib:pixi.js), `./const`×2 (lib:pixi.js), `./utils`×2 (lib:pixi.js), `./renderers/canvas/CanvasRenderer`×2 (lib:pixi.js), `./renderers/webgl/WebGLRenderer`×2 (lib:pixi.js), `./TransformBase`×2 (lib:pixi.js), `../textures/RenderTexture`×2 (lib:pixi.js), `../sprites/Sprite`×2 (lib:pixi.js), `../../renderers/canvas/CanvasRenderer`×2 (lib:pixi.js), `../../renderers/webgl/utils/ObjectRenderer`×2 (lib:pixi.js), `../../renderers/webgl/WebGLRenderer`×2 (lib:pixi.js), `../../../Shader`×2 (lib:pixi.js), `earcut`×2 (lib:pixi.js), `./Matrix`×2 (lib:pixi.js), `./Point`×2 (lib:pixi.js), `./Rectangle`×2 (lib:pixi.js), `../SystemRenderer`×2 (lib:pixi.js), `./utils/RenderTarget`×2 (lib:pixi.js), `url`×2 (lib:pixi.js), `./TextureTransform`×2 (lib:pixi.js) … +210
- **process.***: `cwd`×3 (lib:pixi.js), `mainModule`×3 (p:Bitmap Fonts,core), `binding`×2 (lib:pixi.js), `chdir`×2 (lib:pixi.js), `nextTick`×1 (lib:pixi.js), `title`×1 (lib:pixi.js), `browser`×1 (lib:pixi.js), `env`×1 (lib:pixi.js), `argv`×1 (lib:pixi.js), `version`×1 (lib:pixi.js), `versions`×1 (lib:pixi.js), `on`×1 (lib:pixi.js), `addListener`×1 (lib:pixi.js), `once`×1 (lib:pixi.js), `off`×1 (lib:pixi.js), `removeListener`×1 (lib:pixi.js), `removeAllListeners`×1 (lib:pixi.js), `emit`×1 (lib:pixi.js), `umask`×1 (lib:pixi.js), `platform`×1 (core)
- **global.***: `performance`×5 (lib:pixi.js), `requestAnimationFrame`×4 (lib:pixi.js), `cancelAnimationFrame`×3 (lib:pixi.js), `isMobile`×2 (lib:pixi.js), `PIXI`×1 (lib:pixi.js), `rpgsave`×1 (core)
- **Intl / locale**: `.normalize(`×2 (lib:pixi.js), `toLocaleString`×2 (p:YEP_CoreEngine)
- **workers / threads**: `SharedArrayBuffer`×5 (lib:pixi.js)
- **eval / Function**: `eval(`×50 (p:Bitmap Fonts,p:YEP_CoreEngine,p:YEP_MessageCore,core), `new Function(`×2 (lib:pixi.js)
- **network**: `XMLHttpRequest`×13 (lib:pixi.js,core), `http://...`×11 (lib:pixi.js), `http://mydomain.com/video.mp4`×2 (lib:pixi.js), `https://...`×1 (lib:pixi.js)
- **media**: `.mp4`×4 (lib:pixi.js), `canPlayType`×4 (core), `playVideo`×3 (core), `.webm`×2 (lib:pixi.js)
- **input**: `touchstart`×16 (lib:pixi.js,core), `pointerdown`×12 (lib:pixi.js,core), `keydown`×10 (lib:pixi.js,core), `pointermove`×6 (lib:pixi.js), `ontouchstart`×2 (lib:pixi.js,core), `getGamepads`×2 (core), `wheel`×1 (core)
- **window mgmt**: `moveTo`×17 (lib:pixi.js,p:YEP_CoreEngine), `mozRequestFullScreen`×2 (core), `msRequestFullscreen`×2 (core), `window.close`×1 (core)
- **modern syntax**: `??`×7 (lib:pixi.js), `#ff66a5;`×5 (lib:pixi.js), `#ff2424;`×3 (lib:pixi.js), `#fff;`×3 (lib:pixi.js), `#has(`×1 (lib:pixi.js), `#add(`×1 (lib:pixi.js), `#once(`×1 (lib:pixi.js), `#detach(`×1 (lib:pixi.js), `#ffc3dc;`×1 (lib:pixi.js)
- **nw.***: `gui`×8 (p:YEP_CoreEngine,core), `App.argv`×2 (core)
- **fonts**: `document.fonts`×3 (core), `loadFont`×2 (core)
- **storage**: `localStorage`×10 (core)

### mv-chasm2 — Escaped Chasm 2 (MV 1.6.1): MV 1.6.1, PIXI 4.5.4

- JS bytes: libs 1.4M, core 977k, plugins 178k, other 4102
- libs: js/libs/fpsmeter.js (7571), js/libs/iphone-inline-video.browser.js (3666), js/libs/lz-string.js (6702), js/libs/pixi-picture.js (23k), js/libs/pixi-tilemap.js (44k), js/libs/pixi.js v4.5.4 (1.3M)
- WebAssembly: no .wasm files
- plugins (7 on / 8): TitleCommandPosition, Misc_DeactivateZspeedup, YEP_CoreEngine, Bitmap Fonts, YEP_MessageCore, PlayMsgWndCharSE, AdjustLineHeight
- encryption: {"hasEncryptedImages":false,"hasEncryptedAudio":true,"hasKey":true}; package.json: {"main":"www/index.html","window":{"title":"","toolbar":false,"width":816,"height":624,"icon":"www/icon/icon.png"},"js-flags":"--expose-gc"}
- System.json: {"locale":"en_US","screenWidth":null,"screenHeight":null,"uiAreaWidth":null,"fallbackFonts":null,"mainFontFilename":null,"numberFontFilename":null,"fontSize":null,"windowOpacity":null}
- @font-face: fonts/gamefont.css: GameFont ← mplus-1m-regular.ttf
- assets: audio/bgm/*.rpgmvo 1 (2.3MB), fonts/*.ttf 1 (1.5MB), js/libs/*.js 6 (1.4MB), js/*.js 8 (982kB), js/plugins/*.js 9 (178kB), img/system/*.png 14 (139kB), fonts/Bitmap Fonts/*.json 3 (36kB), data/*.json 15 (31kB), audio/se/*.rpgmvo 3 (30kB), img/characters/*.png 3 (12kB), fonts/Bitmap Fonts/*.png 2 (6252B), img/parallaxes/*.png 2 (1843B), (root)/*.html 1 (1645B), icon/*.png 1 (668B), fonts/*.css 1 (246B), (root)/*.json 1 (235B), (root)/*.txt 1 (53B)
- **typeof X**: `call ✗`×96 (lib:pixi.js), `superClass ✗`×96 (lib:pixi.js), `touc ✗`×12 (lib:pixi.js), `Symbol`×9 (lib:iphone-inline-video.browser.js,lib:pixi.js), `window`×8 (lib:pixi.js), `even ✗`×8 (lib:pixi.js), `module ✗`×7 (lib:lz-string.js,lib:pixi.js), `global ✗`×5 (lib:pixi.js), `thi ✗`×5 (lib:pixi.js), `self`×4 (lib:pixi.js), `Symbo ✗`×4 (lib:pixi.js), `texture_ ✗`×2 (lib:pixi-tilemap.js), `exports ✗`×2 (lib:pixi.js), `fn ✗`×2 (lib:pixi.js), `name`×2 (lib:pixi.js), `cb ✗`×2 (lib:pixi.js), `windo ✗`×2 (lib:pixi.js), `xh ✗`×2 (lib:pixi.js), `inVal ✗`×2 (p:YEP_CoreEngine), `setTimeout`×1 (lib:pixi.js), `clearTimeout`×1 (lib:pixi.js), `defin ✗`×1 (lib:pixi.js), `qs ✗`×1 (lib:pixi.js), `resourc ✗`×1 (lib:pixi.js), `document`×1 (lib:pixi.js), `crossorigin ✗`×1 (lib:pixi.js), `valu ✗`×1 (lib:pixi.js), `clampMargin ✗`×1 (lib:pixi.js), `leftWidth ✗`×1 (lib:pixi.js), `rightWidth ✗`×1 (lib:pixi.js), `topHeight ✗`×1 (lib:pixi.js), `bottomHeight ✗`×1 (lib:pixi.js), `nw ✗`×1 (core), `Util ✗`×1 (core), `AudioContext`×1 (core), `webkitAudioContext ✗`×1 (core), `contex ✗`×1 (core), `this ✗`×1 (core)
- **window.X**: `location`×7 (lib:pixi.js), `document`×7 (lib:pixi.js), `URL`×4 (lib:pixi.js,core), `innerWidth`×4 (p:Community_Basic,p:YEP_CoreEngine,core), `innerHeight`×4 (p:Community_Basic,p:YEP_CoreEngine,core), `_openness ✗`×4 (core), `console`×3 (lib:pixi.js), `navigator`×3 (lib:pixi.js,core), `PointerEvent`×2 (lib:pixi.js), `ArrayBuffer`×2 (lib:pixi.js), `Float32Array`×2 (lib:pixi.js), `Uint32Array`×2 (lib:pixi.js), `Uint16Array`×2 (lib:pixi.js), `moveBy`×2 (p:Community_Basic,p:YEP_CoreEngine), `resizeBy`×2 (p:Community_Basic,p:YEP_CoreEngine), `alert`×2 (core), `event`×1 (lib:fpsmeter.js), `XDomainRequest ✗`×1 (lib:pixi.js), `Image`×1 (lib:pixi.js), `Audio`×1 (lib:pixi.js), `DOMParser`×1 (lib:pixi.js), `webkitURL`×1 (lib:pixi.js), `Blob`×1 (lib:pixi.js), `panda ✗`×1 (lib:pixi.js), `devicePixelRatio`×1 (lib:pixi.js), `WebGLRenderingContext`×1 (lib:pixi.js), `onload`×1 (core), `focus`×1 (p:YEP_CoreEngine), `cordova ✗`×1 (core), `close`×1 (core)
- **document.X**: `createElement`×51 (lib:fpsmeter.js,lib:pixi-tilemap.js,lib:pixi.js,core), `addEventListener`×26 (lib:pixi.js,core), `body`×16 (lib:fpsmeter.js,lib:pixi.js,core), `removeEventListener`×4 (lib:pixi.js), `getElementsByTagName`×3 (core), `fonts`×3 (core), `title`×2 (p:MadeWithMv,core), `fullScreenElement`×2 (core), `cancelFullScreen`×2 (core), `mozCancelFullScreen`×2 (core), `webkitCancelFullScreen`×2 (core), `msExitFullscreen`×2 (core), `visibilityState`×2 (core), `head`×1 (lib:iphone-inline-video.browser.js), `createTextNode`×1 (core), `mozFullScreen`×1 (core), `webkitFullscreenElement`×1 (core), `msFullscreenElement`×1 (core)
- **navigator.X**: `isCocoonJS`×7 (lib:pixi.js), `userAgent`×6 (lib:iphone-inline-video.browser.js,lib:pixi.js,core), `platform`×3 (lib:iphone-inline-video.browser.js,lib:pixi.js), `msPointerEnabled`×2 (lib:pixi.js), `getGamepads`×2 (core), `standalone`×1 (core)
- **new X()**: `TypeError`×148 (lib:pixi.js), `Error`×74 (lib:pixi.js,p:Bitmap Fonts,p:MadeWithMv,p:YEP_CoreEngine,…), `ReferenceError`×50 (lib:pixi.js), `Float32Array`×46 (lib:pixi-picture.js,lib:pixi-tilemap.js,lib:pixi.js,core), `Array`×16 (lib:lz-string.js,lib:pixi.js), `Uint8Array`×13 (lib:lz-string.js,lib:pixi-picture.js,lib:pixi-tilemap.js,lib:pixi.js,…), `Image`×11 (lib:pixi.js,core), `Uint16Array`×8 (lib:pixi-tilemap.js,lib:pixi.js), `XMLHttpRequest`×8 (lib:pixi.js,core), `ArrayBuffer`×3 (lib:pixi-tilemap.js,lib:pixi.js), `Uint32Array`×3 (lib:pixi-tilemap.js,lib:pixi.js), `Int32Array`×3 (lib:pixi.js), `Node`×3 (lib:pixi.js), `Event`×2 (lib:iphone-inline-video.browser.js), `Function`×2 (lib:pixi.js), `RegExp`×2 (lib:pixi.js), `RangeError`×2 (lib:pixi.js), `Audio`×2 (lib:pixi.js,core), `String`×1 (lib:pixi.js), `DOMParser`×1 (lib:pixi.js), `TextMetrics`×1 (lib:pixi.js), `Date`×1 (lib:pixi.js), `AudioContext`×1 (core), `DataView`×1 (core), `Blob`×1 (core)
- **WebGL direct**: `gl.getExtension(`×14 (lib:pixi.js), `gl.texParameteri(`×9 (lib:pixi.js), `gl.activeTexture(`×7 (lib:pixi.js), `gl.bindTexture(`×7 (lib:pixi.js), `gl.texSubImage2D(`×5 (lib:pixi-picture.js,lib:pixi-tilemap.js,lib:pixi.js), `gl.getParameter(`×5 (lib:pixi.js), `gl.disable(`×5 (lib:pixi.js), `gl.enable(`×5 (lib:pixi.js), `gl.drawArrays(`×4 (lib:pixi-tilemap.js,lib:pixi.js), `gl.pixelStorei(`×4 (lib:pixi-tilemap.js,lib:pixi.js), `gl.deleteBuffer(`×4 (lib:pixi.js), `gl.getProgramParameter(`×4 (lib:pixi.js), `gl.readPixels(`×3 (lib:pixi-picture.js,lib:pixi.js), `gl.drawElements(`×3 (lib:pixi-tilemap.js,lib:pixi.js), `gl.texImage2D(`×3 (lib:pixi.js), `getContext('webgl'`×3 (lib:pixi.js,core), `getContext('experimental-webgl'`×3 (lib:pixi.js,core), `gl.getProgramInfoLog(`×3 (lib:pixi.js), `gl.colorMask(`×3 (lib:pixi.js), `gl.stencilOp(`×3 (lib:pixi.js), `gl.bindRenderbuffer(`×2 (lib:pixi.js), `gl.renderbufferStorage(`×2 (lib:pixi.js), `gl.clear(`×2 (lib:pixi.js), `gl.bindFramebuffer(`×2 (lib:pixi.js), `gl.useProgram(`×2 (lib:pixi.js), `gl.deleteProgram(`×2 (lib:pixi.js), `gl.vertexAttribPointer(`×2 (lib:pixi.js), `gl.enableVertexAttribArray(`×2 (lib:pixi.js), `gl.disableVertexAttribArray(`×2 (lib:pixi.js), `gl.attachShader(`×2 (lib:pixi.js), `gl.getError(`×2 (lib:pixi.js), `gl.deleteShader(`×2 (lib:pixi.js), `gl.createShader(`×2 (lib:pixi.js), `gl.shaderSource(`×2 (lib:pixi.js), `gl.compileShader(`×2 (lib:pixi.js), `gl.getShaderParameter(`×2 (lib:pixi.js), `gl.isContextLost(`×2 (lib:pixi.js), `gl.scissor(`×2 (lib:pixi.js), `gl.stencilFunc(`×2 (lib:pixi.js), `gl.getContextAttributes(`×2 (lib:pixi.js), `gl.copyTexSubImage2D(`×1 (lib:pixi-picture.js), `gl.createBuffer(`×1 (lib:pixi.js), `gl.bufferSubData(`×1 (lib:pixi.js), `gl.bufferData(`×1 (lib:pixi.js), `gl.bindBuffer(`×1 (lib:pixi.js), `gl.createFramebuffer(`×1 (lib:pixi.js), `gl.framebufferTexture2D(`×1 (lib:pixi.js), `gl.createRenderbuffer(`×1 (lib:pixi.js), `gl.framebufferRenderbuffer(`×1 (lib:pixi.js), `gl.clearColor(`×1 (lib:pixi.js), `gl.deleteFramebuffer(`×1 (lib:pixi.js), `gl.createTexture(`×1 (lib:pixi.js), `gl.generateMipmap(`×1 (lib:pixi.js), `gl.deleteTexture(`×1 (lib:pixi.js), `gl.createProgram(`×1 (lib:pixi.js), `gl.bindAttribLocation(`×1 (lib:pixi.js), `gl.linkProgram(`×1 (lib:pixi.js), `gl.getShaderInfoLog(`×1 (lib:pixi.js), `gl.getActiveAttrib(`×1 (lib:pixi.js), `gl.getAttribLocation(`×1 (lib:pixi.js) … +8
- **require()**: `../../core`×16 (lib:pixi.js), `../core`×14 (lib:pixi.js), `path`×13 (lib:pixi.js,p:Bitmap Fonts,core), `pixi-gl-core`×12 (lib:pixi.js), `../../const`×12 (lib:pixi.js), `fs`×11 (p:Bitmap Fonts,core), `../math`×10 (lib:pixi.js), `../utils`×10 (lib:pixi.js), `../const`×10 (lib:pixi.js), `../settings`×8 (lib:pixi.js), `nw.gui`×8 (p:YEP_CoreEngine,core), `eventemitter3`×7 (lib:pixi.js), `../../../const`×7 (lib:pixi.js), `../../utils`×6 (lib:pixi.js), `../../../utils`×6 (lib:pixi.js), `../../../math`×5 (lib:pixi.js), `resource-loader`×5 (lib:pixi.js), `./buildLine`×4 (lib:pixi.js), `./mapType`×3 (lib:pixi.js), `ismobilejs`×3 (lib:pixi.js), `./settings`×3 (lib:pixi.js), `../display/Container`×3 (lib:pixi.js), `../textures/Texture`×3 (lib:pixi.js), `../../settings`×3 (lib:pixi.js), `../../../settings`×3 (lib:pixi.js), `./WebGLManager`×3 (lib:pixi.js), `bit-twiddle`×3 (lib:pixi.js), `./BaseTexture`×3 (lib:pixi.js), `./Mesh`×3 (lib:pixi.js), `./GLTexture`×2 (lib:pixi.js), `./setVertexAttribArrays`×2 (lib:pixi.js), `./mapSize`×2 (lib:pixi.js), `./defaultValue`×2 (lib:pixi.js), `mini-signals`×2 (lib:pixi.js), `parse-uri`×2 (lib:pixi.js), `./async`×2 (lib:pixi.js), `./Resource`×2 (lib:pixi.js), `./accessibleTarget`×2 (lib:pixi.js), `./autoDetectRenderer`×2 (lib:pixi.js), `./display/Container`×2 (lib:pixi.js), `./ticker`×2 (lib:pixi.js), `./const`×2 (lib:pixi.js), `./utils`×2 (lib:pixi.js), `./renderers/canvas/CanvasRenderer`×2 (lib:pixi.js), `./renderers/webgl/WebGLRenderer`×2 (lib:pixi.js), `./TransformBase`×2 (lib:pixi.js), `../textures/RenderTexture`×2 (lib:pixi.js), `../sprites/Sprite`×2 (lib:pixi.js), `../../renderers/canvas/CanvasRenderer`×2 (lib:pixi.js), `../../renderers/webgl/utils/ObjectRenderer`×2 (lib:pixi.js), `../../renderers/webgl/WebGLRenderer`×2 (lib:pixi.js), `../../../Shader`×2 (lib:pixi.js), `earcut`×2 (lib:pixi.js), `./Matrix`×2 (lib:pixi.js), `./Point`×2 (lib:pixi.js), `./Rectangle`×2 (lib:pixi.js), `../SystemRenderer`×2 (lib:pixi.js), `./utils/RenderTarget`×2 (lib:pixi.js), `url`×2 (lib:pixi.js), `./TextureTransform`×2 (lib:pixi.js) … +210
- **process.***: `cwd`×3 (lib:pixi.js), `mainModule`×3 (p:Bitmap Fonts,core), `binding`×2 (lib:pixi.js), `chdir`×2 (lib:pixi.js), `nextTick`×1 (lib:pixi.js), `title`×1 (lib:pixi.js), `browser`×1 (lib:pixi.js), `env`×1 (lib:pixi.js), `argv`×1 (lib:pixi.js), `version`×1 (lib:pixi.js), `versions`×1 (lib:pixi.js), `on`×1 (lib:pixi.js), `addListener`×1 (lib:pixi.js), `once`×1 (lib:pixi.js), `off`×1 (lib:pixi.js), `removeListener`×1 (lib:pixi.js), `removeAllListeners`×1 (lib:pixi.js), `emit`×1 (lib:pixi.js), `umask`×1 (lib:pixi.js), `platform`×1 (core)
- **global.***: `performance`×5 (lib:pixi.js), `requestAnimationFrame`×4 (lib:pixi.js), `cancelAnimationFrame`×3 (lib:pixi.js), `isMobile`×2 (lib:pixi.js), `PIXI`×1 (lib:pixi.js), `rpgsave`×1 (core)
- **Intl / locale**: `.normalize(`×2 (lib:pixi.js), `toLocaleString`×2 (p:YEP_CoreEngine)
- **workers / threads**: `SharedArrayBuffer`×5 (lib:pixi.js)
- **eval / Function**: `eval(`×50 (p:Bitmap Fonts,p:YEP_CoreEngine,p:YEP_MessageCore,core), `new Function(`×2 (lib:pixi.js)
- **network**: `XMLHttpRequest`×13 (lib:pixi.js,core), `http://...`×11 (lib:pixi.js), `http://mydomain.com/video.mp4`×2 (lib:pixi.js), `https://...`×1 (lib:pixi.js)
- **media**: `.mp4`×4 (lib:pixi.js), `canPlayType`×4 (core), `playVideo`×3 (core), `.webm`×2 (lib:pixi.js)
- **input**: `touchstart`×16 (lib:pixi.js,core), `pointerdown`×12 (lib:pixi.js,core), `keydown`×10 (lib:pixi.js,core), `pointermove`×6 (lib:pixi.js), `ontouchstart`×2 (lib:pixi.js,core), `getGamepads`×2 (core), `wheel`×1 (core)
- **window mgmt**: `moveTo`×17 (lib:pixi.js,p:YEP_CoreEngine), `mozRequestFullScreen`×2 (core), `msRequestFullscreen`×2 (core), `window.close`×1 (core)
- **modern syntax**: `??`×7 (lib:pixi.js), `#ff66a5;`×5 (lib:pixi.js), `#ff2424;`×3 (lib:pixi.js), `#fff;`×3 (lib:pixi.js), `#has(`×1 (lib:pixi.js), `#add(`×1 (lib:pixi.js), `#once(`×1 (lib:pixi.js), `#detach(`×1 (lib:pixi.js), `#ffc3dc;`×1 (lib:pixi.js)
- **nw.***: `gui`×8 (p:YEP_CoreEngine,core), `App.argv`×2 (core)
- **fonts**: `document.fonts`×3 (core), `loadFont`×2 (core)
- **storage**: `localStorage`×10 (core)

### mv-yep — MV 1.6.1 + 38 Yanfly free plugins (local test project): MV 1.6.1, PIXI 4.5.4

- JS bytes: libs 1.4M, core 977k, plugins 2.2M, other 54k
- libs: js/libs/fpsmeter.js (7571), js/libs/iphone-inline-video.browser.js (3666), js/libs/lz-string.js (6702), js/libs/pixi-picture.js (23k), js/libs/pixi-tilemap.js (44k), js/libs/pixi.js v4.5.4 (1.3M)
- WebAssembly: no .wasm files
- plugins (38 on / 38): YEP_CoreEngine, YEP_BattleEngineCore, YEP_BattleAICore, YEP_BuffsStatesCore, YEP_ElementCore, YEP_EquipCore, YEP_ItemCore, YEP_MainMenuManager, YEP_MessageCore, YEP_MoveRouteCore, YEP_SaveCore, YEP_SkillCore, YEP_AnimateTilesOption, YEP_AutoPassiveStates, YEP_BaseTroopEvents, YEP_EventChasePlayer, YEP_FpsSynchOption, YEP_KeyboardConfig, YEP_LevelUpGrowthEffects, YEP_PatchNotes, YEP_PictureSpritesheets, YEP_QuestJournal, YEP_RegionEvents, YEP_RegionRestrictions, YEP_SaveEventLocations, YEP_ScriptCallPluginCmd, YEP_VictoryAftermath, YEP_X_ActSeqPack1, YEP_X_ActSeqPack2, YEP_X_ActSeqPack3, YEP_X_AnimatedSVEnemies, YEP_X_BattleSysATB, YEP_X_BattleSysCTB, YEP_X_BattleSysSTB, YEP_X_CoreUpdatesOpt, YEP_X_ExtMovePack1, YEP_X_ItemUpgradeSlots, YEP_X_SkillCooldowns
- encryption: {"hasEncryptedImages":false,"hasEncryptedAudio":false,"hasKey":false}; package.json: {"main":"index.html","window":{"title":"mv-plugin-test","toolbar":false,"width":816,"height":624}}
- System.json: {"locale":"en_US","screenWidth":1280,"screenHeight":720,"uiAreaWidth":1280,"fallbackFonts":"Verdana, sans-serif","mainFontFilename":"mplus-1m-regular.woff","numberFontFilename":"mplus-2p-bold-sub.woff","fontSize":26,"windowOpacity":192}
- @font-face: fonts/gamefont.css: GameFont ← mplus-1m-regular.ttf
- assets: audio/bgm/*.ogg 48 (29.9MB), img/characters/*.png 103 (26.0MB), img/battlebacks1/*.png 51 (17.6MB), img/sv_actors/*.png 48 (10.0MB), img/pictures/*.png 144 (7.6MB), img/battlebacks2/*.png 50 (6.7MB), img/parallaxes/*.png 21 (6.3MB), img/titles1/*.png 21 (5.0MB), img/tilesets/*.png 20 (4.5MB), audio/bgs/*.ogg 29 (4.1MB), audio/se/*.ogg 345 (4.1MB), img/enemies/*.png 105 (2.7MB), js/plugins/*.js 38 (2.2MB), img/sv_enemies/*.png 105 (2.0MB), fonts/*.ttf 1 (1.5MB), audio/me/*.ogg 27 (1.5MB), js/libs/*.js 6 (1.4MB), data/*.json 23 (1.4MB), img/faces/*.png 15 (1.3MB), js/*.js 8 (1.0MB), img/system/*.png 15 (700kB), img/titles2/*.png 2 (161kB), fonts/Bitmap Fonts/*.json 3 (36kB), fonts/Bitmap Fonts/*.png 2 (6252B), (root)/*.html 1 (1645B)
- **typeof X**: `call ✗`×96 (lib:pixi.js), `superClass ✗`×96 (lib:pixi.js), `touc ✗`×12 (lib:pixi.js), `Symbol`×9 (lib:iphone-inline-video.browser.js,lib:pixi.js), `window`×8 (lib:pixi.js), `even ✗`×8 (lib:pixi.js), `module ✗`×7 (lib:lz-string.js,lib:pixi.js), `thi ✗`×7 (lib:pixi.js,p:YEP_X_AnimatedSVEnemies), `global ✗`×5 (lib:pixi.js), `self`×4 (lib:pixi.js), `Symbo ✗`×4 (lib:pixi.js), `contex ✗`×3 (p:YEP_X_CoreUpdatesOpt,core), `texture_ ✗`×2 (lib:pixi-tilemap.js), `exports ✗`×2 (lib:pixi.js), `fn ✗`×2 (lib:pixi.js), `name`×2 (lib:pixi.js), `cb ✗`×2 (lib:pixi.js), `windo ✗`×2 (lib:pixi.js), `xh ✗`×2 (lib:pixi.js), `inVal ✗`×2 (p:YEP_CoreEngine), `Util ✗`×2 (p:YEP_X_CoreUpdatesOpt,core), `nw ✗`×2 (p:YEP_X_CoreUpdatesOpt,core), `setTimeout`×1 (lib:pixi.js), `clearTimeout`×1 (lib:pixi.js), `defin ✗`×1 (lib:pixi.js), `qs ✗`×1 (lib:pixi.js), `resourc ✗`×1 (lib:pixi.js), `document`×1 (lib:pixi.js), `crossorigin ✗`×1 (lib:pixi.js), `valu ✗`×1 (lib:pixi.js), `clampMargin ✗`×1 (lib:pixi.js), `leftWidth ✗`×1 (lib:pixi.js), `rightWidth ✗`×1 (lib:pixi.js), `topHeight ✗`×1 (lib:pixi.js), `bottomHeight ✗`×1 (lib:pixi.js), `AudioContext`×1 (core), `webkitAudioContext ✗`×1 (core), `this ✗`×1 (core)
- **window.X**: `_openness ✗`×12 (p:YEP_X_CoreUpdatesOpt,core), `location`×8 (lib:pixi.js,p:YEP_PatchNotes), `URL`×8 (lib:pixi.js,p:YEP_X_CoreUpdatesOpt,core), `document`×7 (lib:pixi.js), `console`×3 (lib:pixi.js), `navigator`×3 (lib:pixi.js,core), `innerWidth`×3 (p:YEP_CoreEngine,core), `innerHeight`×3 (p:YEP_CoreEngine,core), `PointerEvent`×2 (lib:pixi.js), `ArrayBuffer`×2 (lib:pixi.js), `Float32Array`×2 (lib:pixi.js), `Uint32Array`×2 (lib:pixi.js), `Uint16Array`×2 (lib:pixi.js), `alert`×2 (core), `event`×1 (lib:fpsmeter.js), `XDomainRequest ✗`×1 (lib:pixi.js), `Image`×1 (lib:pixi.js), `Audio`×1 (lib:pixi.js), `DOMParser`×1 (lib:pixi.js), `webkitURL`×1 (lib:pixi.js), `Blob`×1 (lib:pixi.js), `panda ✗`×1 (lib:pixi.js), `devicePixelRatio`×1 (lib:pixi.js), `WebGLRenderingContext`×1 (lib:pixi.js), `onload`×1 (core), `moveBy`×1 (p:YEP_CoreEngine), `resizeBy`×1 (p:YEP_CoreEngine), `focus`×1 (p:YEP_CoreEngine), `open`×1 (p:YEP_PatchNotes), `cordova ✗`×1 (core), `close`×1 (core)
- **document.X**: `createElement`×57 (lib:fpsmeter.js,lib:pixi-tilemap.js,lib:pixi.js,p:YEP_X_CoreUpdatesOpt,…), `addEventListener`×50 (lib:pixi.js,p:YEP_X_CoreUpdatesOpt,core), `body`×17 (lib:fpsmeter.js,lib:pixi.js,p:YEP_X_CoreUpdatesOpt,core), `fonts`×6 (p:YEP_X_CoreUpdatesOpt,core), `removeEventListener`×5 (lib:pixi.js,p:YEP_X_CoreUpdatesOpt), `getElementsByTagName`×3 (core), `fullScreenElement`×2 (core), `cancelFullScreen`×2 (core), `mozCancelFullScreen`×2 (core), `webkitCancelFullScreen`×2 (core), `msExitFullscreen`×2 (core), `visibilityState`×2 (core), `head`×1 (lib:iphone-inline-video.browser.js), `createTextNode`×1 (core), `mozFullScreen`×1 (core), `webkitFullscreenElement`×1 (core), `msFullscreenElement`×1 (core), `title`×1 (core)
- **navigator.X**: `isCocoonJS`×7 (lib:pixi.js), `userAgent`×6 (lib:iphone-inline-video.browser.js,lib:pixi.js,core), `platform`×3 (lib:iphone-inline-video.browser.js,lib:pixi.js), `msPointerEnabled`×2 (lib:pixi.js), `getGamepads`×2 (core), `standalone`×1 (core)
- **new X()**: `TypeError`×148 (lib:pixi.js), `Error`×82 (lib:pixi.js,p:YEP_BattleAICore,p:YEP_CoreEngine,p:YEP_ItemCore,…), `ReferenceError`×50 (lib:pixi.js), `Float32Array`×47 (lib:pixi-picture.js,lib:pixi-tilemap.js,lib:pixi.js,p:YEP_X_CoreUpdatesOpt,…), `Uint8Array`×17 (lib:lz-string.js,lib:pixi-picture.js,lib:pixi-tilemap.js,lib:pixi.js,…), `Array`×16 (lib:lz-string.js,lib:pixi.js), `XMLHttpRequest`×14 (lib:pixi.js,p:YEP_X_CoreUpdatesOpt,core), `Image`×14 (lib:pixi.js,p:YEP_X_CoreUpdatesOpt,core), `Uint16Array`×8 (lib:pixi-tilemap.js,lib:pixi.js), `Function`×4 (lib:pixi.js,p:YEP_AutoPassiveStates), `ArrayBuffer`×3 (lib:pixi-tilemap.js,lib:pixi.js), `Uint32Array`×3 (lib:pixi-tilemap.js,lib:pixi.js), `Int32Array`×3 (lib:pixi.js), `Node`×3 (lib:pixi.js), `Event`×2 (lib:iphone-inline-video.browser.js), `RegExp`×2 (lib:pixi.js), `RangeError`×2 (lib:pixi.js), `Audio`×2 (lib:pixi.js,core), `DataView`×2 (p:YEP_X_CoreUpdatesOpt,core), `Blob`×2 (p:YEP_X_CoreUpdatesOpt,core), `String`×1 (lib:pixi.js), `DOMParser`×1 (lib:pixi.js), `TextMetrics`×1 (lib:pixi.js), `Date`×1 (lib:pixi.js), `AudioContext`×1 (core)
- **WebGL direct**: `gl.getExtension(`×14 (lib:pixi.js), `gl.texParameteri(`×9 (lib:pixi.js), `gl.activeTexture(`×7 (lib:pixi.js), `gl.bindTexture(`×7 (lib:pixi.js), `gl.texSubImage2D(`×5 (lib:pixi-picture.js,lib:pixi-tilemap.js,lib:pixi.js), `gl.getParameter(`×5 (lib:pixi.js), `gl.disable(`×5 (lib:pixi.js), `gl.enable(`×5 (lib:pixi.js), `gl.drawArrays(`×4 (lib:pixi-tilemap.js,lib:pixi.js), `gl.pixelStorei(`×4 (lib:pixi-tilemap.js,lib:pixi.js), `gl.deleteBuffer(`×4 (lib:pixi.js), `gl.getProgramParameter(`×4 (lib:pixi.js), `gl.readPixels(`×3 (lib:pixi-picture.js,lib:pixi.js), `gl.drawElements(`×3 (lib:pixi-tilemap.js,lib:pixi.js), `gl.texImage2D(`×3 (lib:pixi.js), `getContext('webgl'`×3 (lib:pixi.js,core), `getContext('experimental-webgl'`×3 (lib:pixi.js,core), `gl.getProgramInfoLog(`×3 (lib:pixi.js), `gl.colorMask(`×3 (lib:pixi.js), `gl.stencilOp(`×3 (lib:pixi.js), `gl.bindRenderbuffer(`×2 (lib:pixi.js), `gl.renderbufferStorage(`×2 (lib:pixi.js), `gl.clear(`×2 (lib:pixi.js), `gl.bindFramebuffer(`×2 (lib:pixi.js), `gl.useProgram(`×2 (lib:pixi.js), `gl.deleteProgram(`×2 (lib:pixi.js), `gl.vertexAttribPointer(`×2 (lib:pixi.js), `gl.enableVertexAttribArray(`×2 (lib:pixi.js), `gl.disableVertexAttribArray(`×2 (lib:pixi.js), `gl.attachShader(`×2 (lib:pixi.js), `gl.getError(`×2 (lib:pixi.js), `gl.deleteShader(`×2 (lib:pixi.js), `gl.createShader(`×2 (lib:pixi.js), `gl.shaderSource(`×2 (lib:pixi.js), `gl.compileShader(`×2 (lib:pixi.js), `gl.getShaderParameter(`×2 (lib:pixi.js), `gl.isContextLost(`×2 (lib:pixi.js), `gl.scissor(`×2 (lib:pixi.js), `gl.stencilFunc(`×2 (lib:pixi.js), `gl.getContextAttributes(`×2 (lib:pixi.js), `gl.flush(`×2 (p:YEP_X_CoreUpdatesOpt,core), `gl.copyTexSubImage2D(`×1 (lib:pixi-picture.js), `gl.createBuffer(`×1 (lib:pixi.js), `gl.bufferSubData(`×1 (lib:pixi.js), `gl.bufferData(`×1 (lib:pixi.js), `gl.bindBuffer(`×1 (lib:pixi.js), `gl.createFramebuffer(`×1 (lib:pixi.js), `gl.framebufferTexture2D(`×1 (lib:pixi.js), `gl.createRenderbuffer(`×1 (lib:pixi.js), `gl.framebufferRenderbuffer(`×1 (lib:pixi.js), `gl.clearColor(`×1 (lib:pixi.js), `gl.deleteFramebuffer(`×1 (lib:pixi.js), `gl.createTexture(`×1 (lib:pixi.js), `gl.generateMipmap(`×1 (lib:pixi.js), `gl.deleteTexture(`×1 (lib:pixi.js), `gl.createProgram(`×1 (lib:pixi.js), `gl.bindAttribLocation(`×1 (lib:pixi.js), `gl.linkProgram(`×1 (lib:pixi.js), `gl.getShaderInfoLog(`×1 (lib:pixi.js), `gl.getActiveAttrib(`×1 (lib:pixi.js) … +8
- **require()**: `nw.gui`×46 (p:YEP_AutoPassiveStates,p:YEP_BattleAICore,p:YEP_BattleEngineCore,p:YEP_BuffsStatesCore,…), `../../core`×16 (lib:pixi.js), `../core`×14 (lib:pixi.js), `fs`×14 (p:YEP_X_CoreUpdatesOpt,core), `pixi-gl-core`×12 (lib:pixi.js), `../../const`×12 (lib:pixi.js), `path`×12 (lib:pixi.js,p:YEP_X_CoreUpdatesOpt,core), `../math`×10 (lib:pixi.js), `../utils`×10 (lib:pixi.js), `../const`×10 (lib:pixi.js), `../settings`×8 (lib:pixi.js), `eventemitter3`×7 (lib:pixi.js), `../../../const`×7 (lib:pixi.js), `../../utils`×6 (lib:pixi.js), `../../../utils`×6 (lib:pixi.js), `../../../math`×5 (lib:pixi.js), `resource-loader`×5 (lib:pixi.js), `./buildLine`×4 (lib:pixi.js), `./mapType`×3 (lib:pixi.js), `ismobilejs`×3 (lib:pixi.js), `./settings`×3 (lib:pixi.js), `../display/Container`×3 (lib:pixi.js), `../textures/Texture`×3 (lib:pixi.js), `../../settings`×3 (lib:pixi.js), `../../../settings`×3 (lib:pixi.js), `./WebGLManager`×3 (lib:pixi.js), `bit-twiddle`×3 (lib:pixi.js), `./BaseTexture`×3 (lib:pixi.js), `./Mesh`×3 (lib:pixi.js), `./GLTexture`×2 (lib:pixi.js), `./setVertexAttribArrays`×2 (lib:pixi.js), `./mapSize`×2 (lib:pixi.js), `./defaultValue`×2 (lib:pixi.js), `mini-signals`×2 (lib:pixi.js), `parse-uri`×2 (lib:pixi.js), `./async`×2 (lib:pixi.js), `./Resource`×2 (lib:pixi.js), `./accessibleTarget`×2 (lib:pixi.js), `./autoDetectRenderer`×2 (lib:pixi.js), `./display/Container`×2 (lib:pixi.js), `./ticker`×2 (lib:pixi.js), `./const`×2 (lib:pixi.js), `./utils`×2 (lib:pixi.js), `./renderers/canvas/CanvasRenderer`×2 (lib:pixi.js), `./renderers/webgl/WebGLRenderer`×2 (lib:pixi.js), `./TransformBase`×2 (lib:pixi.js), `../textures/RenderTexture`×2 (lib:pixi.js), `../sprites/Sprite`×2 (lib:pixi.js), `../../renderers/canvas/CanvasRenderer`×2 (lib:pixi.js), `../../renderers/webgl/utils/ObjectRenderer`×2 (lib:pixi.js), `../../renderers/webgl/WebGLRenderer`×2 (lib:pixi.js), `../../../Shader`×2 (lib:pixi.js), `earcut`×2 (lib:pixi.js), `./Matrix`×2 (lib:pixi.js), `./Point`×2 (lib:pixi.js), `./Rectangle`×2 (lib:pixi.js), `../SystemRenderer`×2 (lib:pixi.js), `./utils/RenderTarget`×2 (lib:pixi.js), `url`×2 (lib:pixi.js), `./TextureTransform`×2 (lib:pixi.js) … +210
- **process.***: `cwd`×3 (lib:pixi.js), `binding`×2 (lib:pixi.js), `chdir`×2 (lib:pixi.js), `mainModule`×2 (p:YEP_X_CoreUpdatesOpt,core), `nextTick`×1 (lib:pixi.js), `title`×1 (lib:pixi.js), `browser`×1 (lib:pixi.js), `env`×1 (lib:pixi.js), `argv`×1 (lib:pixi.js), `version`×1 (lib:pixi.js), `versions`×1 (lib:pixi.js), `on`×1 (lib:pixi.js), `addListener`×1 (lib:pixi.js), `once`×1 (lib:pixi.js), `off`×1 (lib:pixi.js), `removeListener`×1 (lib:pixi.js), `removeAllListeners`×1 (lib:pixi.js), `emit`×1 (lib:pixi.js), `umask`×1 (lib:pixi.js), `platform`×1 (core)
- **global.***: `performance`×5 (lib:pixi.js), `requestAnimationFrame`×4 (lib:pixi.js), `rpgsave`×4 (p:YEP_SaveCore,other:js/plugins.js,core), `cancelAnimationFrame`×3 (lib:pixi.js), `isMobile`×2 (lib:pixi.js), `PIXI`×1 (lib:pixi.js)
- **Intl / locale**: `.normalize(`×2 (lib:pixi.js), `toLocaleString`×2 (p:YEP_CoreEngine)
- **workers / threads**: `SharedArrayBuffer`×5 (lib:pixi.js)
- **eval / Function**: `eval(`×339 (p:YEP_BattleAICore,p:YEP_BattleEngineCore,p:YEP_BuffsStatesCore,p:YEP_CoreEngine,…), `new Function(`×4 (lib:pixi.js,p:YEP_AutoPassiveStates)
- **network**: `XMLHttpRequest`×19 (lib:pixi.js,p:YEP_X_CoreUpdatesOpt,core), `http://...`×11 (lib:pixi.js), `http://mydomain.com/video.mp4`×2 (lib:pixi.js), `http://forums.rpgmakerweb.com/`×2 (p:YEP_X_CoreUpdatesOpt), `https://...`×1 (lib:pixi.js), `http://forums.rpgmakerweb.com/index.php?/topic/`×1 (p:YEP_FpsSynchOption), `https://forums.rpgmakerweb.com/index.php?threads/`×1 (p:YEP_QuestJournal)
- **media**: `playVideo`×7 (p:YEP_X_CoreUpdatesOpt,core), `.mp4`×4 (lib:pixi.js), `canPlayType`×4 (core), `.webm`×2 (lib:pixi.js)
- **input**: `touchstart`×21 (lib:pixi.js,p:YEP_X_CoreUpdatesOpt,core), `keydown`×16 (lib:pixi.js,p:YEP_X_CoreUpdatesOpt,core), `pointerdown`×13 (lib:pixi.js,p:YEP_X_CoreUpdatesOpt,core), `pointermove`×6 (lib:pixi.js), `ontouchstart`×3 (lib:pixi.js,p:YEP_X_CoreUpdatesOpt,core), `wheel`×2 (p:YEP_X_CoreUpdatesOpt,core), `getGamepads`×2 (core)
- **window mgmt**: `moveTo`×17 (lib:pixi.js,p:YEP_CoreEngine), `mozRequestFullScreen`×2 (core), `msRequestFullscreen`×2 (core), `window.close`×1 (core)
- **modern syntax**: `??`×7 (lib:pixi.js), `#ff66a5;`×5 (lib:pixi.js), `#ff2424;`×3 (lib:pixi.js), `#fff;`×3 (lib:pixi.js), `#has(`×1 (lib:pixi.js), `#add(`×1 (lib:pixi.js), `#once(`×1 (lib:pixi.js), `#detach(`×1 (lib:pixi.js), `#ffc3dc;`×1 (lib:pixi.js)
- **nw.***: `gui`×46 (p:YEP_AutoPassiveStates,p:YEP_BattleAICore,p:YEP_BattleEngineCore,p:YEP_BuffsStatesCore,…), `App.argv`×4 (p:YEP_X_CoreUpdatesOpt,core)
- **storage**: `localStorage`×18 (p:YEP_X_CoreUpdatesOpt,core)
- **fonts**: `document.fonts`×6 (p:YEP_X_CoreUpdatesOpt,core), `loadFont`×2 (core)

### mz-visu — VisuStella MZ sample (MZ 1.9.0): MZ 1.9.0, PIXI 5.3.12

- JS bytes: libs 1.9M, core 980k, plugins 5.3M, other 1.3M
- libs: js/libs/effekseer.min.js (194k), js/libs/effekseer.wasm (1.2M), js/libs/localforage.min.js (30k), js/libs/pako.min.js (46k), js/libs/pixi.js v5.3.12 (1.5M), js/libs/vorbisdecoder.js v1.0.1 (81k)
- WebAssembly: js/libs/effekseer.wasm (1.2M); base64-embedded in js/libs/vorbisdecoder.js
- plugins (10 on / 13): VisuMZ_0_CoreEngine, VisuMZ_1_BattleCore, VisuMZ_1_ElementStatusCore, VisuMZ_1_EventsMoveCore, VisuMZ_1_ItemsEquipsCore, VisuMZ_1_MainMenuCore, VisuMZ_1_MessageCore, VisuMZ_1_OptionsCore, VisuMZ_1_SaveCore, VisuMZ_1_SkillsStatesCore
- encryption: {"hasEncryptedImages":false,"hasEncryptedAudio":false,"hasKey":false}; package.json: {"main":"index.html","window":{"title":"VisuStella MZ","width":1280,"height":720,"position":"center","icon":"icon/icon.png"},"chromium-args":"--force-color-profile=srgb"}
- System.json: {"locale":"en_US","screenWidth":1280,"screenHeight":720,"uiAreaWidth":1280,"fallbackFonts":"Verdana, sans-serif","mainFontFilename":"mplus-1m-regular.woff","numberFontFilename":"mplus-2p-bold-sub.woff","fontSize":26,"windowOpacity":192}
- assets: audio/bgm/*.ogg 48 (29.9MB), img/characters/*.png 103 (26.0MB), img/battlebacks1/*.png 51 (17.6MB), img/sv_actors/*.png 48 (10.0MB), img/pictures/*.png 144 (7.6MB), img/battlebacks2/*.png 50 (6.7MB), img/parallaxes/*.png 21 (6.3MB), js/plugins/*.js 11 (5.3MB), img/titles1/*.png 21 (5.0MB), img/tilesets/*.png 20 (4.5MB), audio/bgs/*.ogg 29 (4.1MB), audio/se/*.ogg 345 (4.1MB), img/enemies/*.png 105 (2.7MB), js/*.js 8 (2.3MB), img/sv_enemies/*.png 105 (2.0MB), effects/*.efkefc 120 (1.9MB), js/libs/*.js 5 (1.9MB), audio/me/*.ogg 27 (1.5MB), data/*.json 23 (1.4MB), img/faces/*.png 15 (1.3MB), js/libs/*.wasm 1 (1.2MB), fonts/*.woff 2 (1.0MB), img/system/*.png 12 (652kB), effects/Texture/*.png 48 (576kB), effects/Model/*.efkmodel 7 (281kB)
- **require()**: `fs`×11 (lib:effekseer.min.js,lib:vorbisdecoder.js,p:VisuMZ_0_CoreEngine,p:VisuMZ_1_MessageCore,…), `path`×5 (lib:effekseer.min.js,lib:vorbisdecoder.js,core), `nw.gui`×1 (p:VisuMZ_0_CoreEngine)
- **process.***: `versions`×4 (lib:effekseer.min.js,lib:vorbisdecoder.js), `mainModule`×2 (core)
- **typeof X**: `touc ✗`×14 (lib:pixi.js), `tempEven ✗`×10 (lib:pixi.js), `window`×9 (lib:effekseer.min.js,lib:localforage.min.js,lib:pako.min.js,lib:pixi.js,…), `Symbol`×7 (lib:effekseer.min.js,lib:localforage.min.js,lib:pixi.js), `self`×6 (lib:localforage.min.js,lib:pako.min.js,lib:pixi.js), `fetch`×5 (lib:effekseer.min.js,lib:localforage.min.js,lib:vorbisdecoder.js), `global ✗`×5 (lib:localforage.min.js,lib:pako.min.js,lib:pixi.js), `require ✗`×5 (lib:localforage.min.js,lib:pako.min.js,core), `thi ✗`×5 (lib:pixi.js), `proces ✗`×4 (lib:effekseer.min.js,lib:vorbisdecoder.js), `SDL ✗`×4 (lib:effekseer.min.js), `windo ✗`×4 (lib:effekseer.min.js,lib:pixi.js), `arguments ✗`×3 (lib:effekseer.min.js,lib:localforage.min.js,lib:vorbisdecoder.js), `WebAssembl ✗`×3 (lib:effekseer.min.js,lib:vorbisdecoder.js), `TextDecoder`×3 (lib:effekseer.min.js,lib:vorbisdecoder.js), `Browse ✗`×3 (lib:effekseer.min.js), `navigator`×3 (lib:effekseer.min.js,lib:pixi.js), `define ✗`×3 (lib:effekseer.min.js,lib:localforage.min.js,lib:pako.min.js), `onerror`×3 (lib:effekseer.min.js), `fn ✗`×3 (lib:pixi.js), `nw ✗`×3 (core,p:VisuMZ_0_CoreEngine), `importScripts ✗`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `read ✗`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `readbuffer ✗`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `scriptArgs ✗`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `quit ✗`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `print`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `console`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `printErr ✗`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `WebAssembly`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `setImmediate ✗`×2 (lib:effekseer.min.js,lib:pixi.js), `MozBlobBuilder ✗`×2 (lib:effekseer.min.js,lib:localforage.min.js), `canva ✗`×2 (lib:effekseer.min.js), `audioSr ✗`×2 (lib:effekseer.min.js), `Symbo ✗`×2 (lib:effekseer.min.js,lib:localforage.min.js), `indexedDB`×2 (lib:localforage.min.js), `openDatabase ✗`×2 (lib:localforage.min.js), `undefined`×2 (lib:pixi.js), `promis ✗`×2 (lib:pixi.js), `option ✗`×2 (lib:pixi.js), `name`×2 (lib:pixi.js), `xh ✗`×2 (lib:pixi.js), `cb ✗`×2 (lib:pixi.js), `styl ✗`×2 (lib:pixi.js), `Reflect`×2 (lib:pixi.js), `Reflec ✗`×2 (lib:pixi.js), `this ✗`×2 (p:VisuMZ_1_BattleCore,core), `_0x1948b8 ✗`×2 (p:VisuMZ_1_ItemsEquipsCore), `document`×1 (lib:effekseer.min.js), `__filename ✗`×1 (lib:effekseer.min.js), `sig ✗`×1 (lib:effekseer.min.js), `dateNow ✗`×1 (lib:effekseer.min.js), `arg ✗`×1 (lib:effekseer.min.js), `WebKitBlobBuilder ✗`×1 (lib:effekseer.min.js), `requestAnimationFrame`×1 (lib:effekseer.min.js), `screen`×1 (lib:effekseer.min.js), `AudioContext`×1 (lib:effekseer.min.js), `webGLContextAttribute ✗`×1 (lib:effekseer.min.js), `JSEvents ✗`×1 (lib:effekseer.min.js), `upvecVector ✗`×1 (lib:effekseer.min.js) … +48
- **window.X**: `location`×10 (lib:pixi.js,core), `document`×7 (lib:pixi.js), `performance`×5 (lib:pixi.js), `navigator`×5 (lib:pixi.js,core), `requestAnimationFrame`×4 (lib:pixi.js), `createImageBitmap`×4 (lib:pixi.js), `URL`×3 (lib:effekseer.min.js,lib:pixi.js), `AudioContext`×3 (lib:effekseer.min.js,core), `cancelAnimationFrame`×3 (lib:pixi.js), `console`×3 (lib:pixi.js), `innerWidth`×3 (lib:pixi.js,core), `innerHeight`×3 (lib:pixi.js,core), `webkitURL`×2 (lib:effekseer.min.js,lib:pixi.js), `scrollX`×2 (lib:effekseer.min.js), `scrollY`×2 (lib:effekseer.min.js), `Promise`×2 (lib:pixi.js), `ArrayBuffer`×2 (lib:pixi.js), `Float32Array`×2 (lib:pixi.js), `Uint32Array`×2 (lib:pixi.js), `Uint16Array`×2 (lib:pixi.js), `Uint8Array`×2 (lib:pixi.js), `Int32Array`×2 (lib:pixi.js), `PointerEvent`×2 (lib:pixi.js), `DOMParser`×2 (lib:pixi.js), `top`×2 (core), `pageXOffset`×1 (lib:effekseer.min.js), `pageYOffset`×1 (lib:effekseer.min.js), `setTimeout`×1 (lib:pixi.js), `devicePixelRatio`×1 (lib:pixi.js), `WebGLRenderingContext`×1 (lib:pixi.js), `OffscreenCanvas`×1 (lib:pixi.js), `WebGL2RenderingContext`×1 (lib:pixi.js), `XDomainRequest ✗`×1 (lib:pixi.js), `Image`×1 (lib:pixi.js), `Audio`×1 (lib:pixi.js), `origin`×1 (lib:pixi.js), `Blob`×1 (lib:pixi.js), `indexedDB`×1 (core), `mozIndexedDB ✗`×1 (core), `webkitIndexedDB ✗`×1 (core), `scrollTo`×1 (core), `cordova ✗`×1 (core), `moveBy`×1 (core), `resizeBy`×1 (core)
- **navigator.X**: `userAgent`×13 (lib:localforage.min.js,lib:pixi.js,core), `platform`×3 (lib:localforage.min.js,lib:pixi.js), `maxTouchPoints`×3 (lib:pixi.js), `languages`×2 (lib:effekseer.min.js), `msPointerEnabled`×2 (lib:pixi.js), `standalone`×2 (core), `getGamepads`×2 (core), `isCocoonJS`×1 (lib:pixi.js)
- **document.X**: `createElement`×49 (lib:effekseer.min.js,lib:localforage.min.js,lib:pixi.js,core), `addEventListener`×30 (lib:effekseer.min.js,lib:pixi.js,core), `body`×20 (lib:pixi.js,core), `currentScript`×8 (lib:effekseer.min.js,lib:vorbisdecoder.js,core), `removeEventListener`×4 (lib:pixi.js), `getElementById`×4 (core), `title`×3 (lib:effekseer.min.js,lib:vorbisdecoder.js,core), `documentElement`×3 (lib:localforage.min.js,core), `fonts`×3 (core), `cancelFullScreen`×2 (core), `mozCancelFullScreen`×2 (core), `webkitCancelFullScreen`×2 (core), `createTextNode`×1 (lib:localforage.min.js), `fullScreenElement`×1 (core), `mozFullScreen`×1 (core), `webkitFullscreenElement`×1 (core), `visibilityState`×1 (core), `hasFocus`×1 (core)
- **new X()**: `Error`×110 (lib:localforage.min.js,lib:pako.min.js,lib:pixi.js,core), `Float32Array`×67 (lib:effekseer.min.js,lib:localforage.min.js,lib:pixi.js,lib:vorbisdecoder.js,…), `Function`×56 (lib:pixi.js,p:VisuMZ_0_CoreEngine,p:VisuMZ_1_BattleCore,p:VisuMZ_1_ElementStatusCore,…), `Uint8Array`×38 (lib:effekseer.min.js,lib:localforage.min.js,lib:pako.min.js,lib:pixi.js,…), `RegExp`×31 (lib:effekseer.min.js,lib:pixi.js,p:VisuMZ_0_CoreEngine,p:VisuMZ_1_BattleCore,…), `TypeError`×20 (lib:effekseer.min.js,lib:localforage.min.js,lib:pako.min.js,lib:pixi.js), `Date`×19 (lib:effekseer.min.js,lib:pixi.js,p:VisuMZ_1_SaveCore), `Array`×19 (lib:effekseer.min.js,lib:localforage.min.js,lib:pako.min.js,lib:pixi.js), `Uint16Array`×14 (lib:effekseer.min.js,lib:localforage.min.js,lib:pixi.js,lib:vorbisdecoder.js), `Promise`×14 (lib:effekseer.min.js,lib:pixi.js,lib:vorbisdecoder.js,p:VisuMZ_0_CoreEngine,…), `Image`×11 (lib:effekseer.min.js,lib:pixi.js,p:VisuMZ_0_CoreEngine,p:VisuMZ_1_MainMenuCore,…), `XMLHttpRequest`×11 (lib:effekseer.min.js,lib:pixi.js,core,p:VisuMZ_0_CoreEngine,…), `Int32Array`×10 (lib:effekseer.min.js,lib:localforage.min.js,lib:pixi.js,lib:vorbisdecoder.js), `Uint32Array`×8 (lib:effekseer.min.js,lib:localforage.min.js,lib:pixi.js,lib:vorbisdecoder.js), `ArrayBuffer`×8 (lib:localforage.min.js,lib:pixi.js), `Blob`×6 (lib:effekseer.min.js,lib:localforage.min.js,core), `TextDecoder`×4 (lib:effekseer.min.js,lib:vorbisdecoder.js), `Int8Array`×4 (lib:effekseer.min.js,lib:localforage.min.js,lib:pixi.js,lib:vorbisdecoder.js), `Int16Array`×4 (lib:effekseer.min.js,lib:localforage.min.js,lib:pixi.js,lib:vorbisdecoder.js), `Float64Array`×3 (lib:effekseer.min.js,lib:localforage.min.js,lib:vorbisdecoder.js), `Node`×3 (lib:pixi.js), `AudioContext`×2 (lib:effekseer.min.js,core), `DataView`×2 (core), `Uint8ClampedArray`×1 (lib:localforage.min.js), `String`×1 (lib:pixi.js), `RangeError`×1 (lib:pixi.js), `Audio`×1 (lib:pixi.js), `DOMParser`×1 (lib:pixi.js), `TextMetrics`×1 (lib:pixi.js), `OffscreenCanvas`×1 (lib:pixi.js), `Worker`×1 (lib:vorbisdecoder.js), `FontFace`×1 (core)
- **Intl / locale**: `toLocaleString`×3 (p:VisuMZ_0_CoreEngine), `.normalize(`×2 (lib:effekseer.min.js), `localeCompare`×2 (p:VisuMZ_1_ItemsEquipsCore,p:VisuMZ_1_SkillsStatesCore)
- **WebAssembly**: `instantiateStreaming`×4 (lib:effekseer.min.js,lib:vorbisdecoder.js), `Function`×2 (lib:effekseer.min.js), `Table`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `Memory`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `RuntimeError`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `instantiate`×2 (lib:effekseer.min.js,lib:vorbisdecoder.js), `Module`×1 (lib:effekseer.min.js), `Instance`×1 (lib:effekseer.min.js)
- **network**: `XMLHttpRequest`×21 (lib:effekseer.min.js,lib:pixi.js,lib:vorbisdecoder.js,core,…), `http://...`×11 (lib:pixi.js), `fetch(`×5 (lib:effekseer.min.js,lib:vorbisdecoder.js,core), `https://...`×1 (lib:pixi.js), `https://sheets.google.com`×1 (p:VisuMZ_1_MessageCore), `https://code.visualstudio.com/`×1 (p:VisuMZ_1_MessageCore), `https://www.facebook.com/Visustella\\\`×1 (other:js/plugins.js), `https://www.patreon.com/join/visustella\\\`×1 (other:js/plugins.js), `https://twitter.com/visustella\\\`×1 (other:js/plugins.js)
- **input**: `touchstart`×16 (lib:effekseer.min.js,lib:pixi.js,core), `keydown`×11 (lib:pixi.js,p:VisuMZ_1_OptionsCore,core), `pointerdown`×11 (lib:pixi.js), `pointermove`×6 (lib:pixi.js), `requestPointerLock`×5 (lib:effekseer.min.js), `wheel`×4 (lib:effekseer.min.js,core), `getGamepads`×4 (p:VisuMZ_0_CoreEngine,core), `ontouchstart`×2 (lib:pixi.js,core)
- **window mgmt**: `moveTo`×12 (lib:pixi.js,p:VisuMZ_1_MessageCore,other:js/plugins.js), `resizeTo`×7 (lib:pixi.js), `requestFullscreen`×6 (lib:effekseer.min.js), `exitFullscreen`×4 (lib:effekseer.min.js), `mozRequestFullScreen`×3 (lib:effekseer.min.js,core), `webkitRequestFullscreen`×2 (lib:effekseer.min.js), `App.quit`×2 (core), `msRequestFullscreen`×1 (lib:effekseer.min.js)
- **WebGL direct**: `gl.getExtension(`×21 (lib:pixi.js), `gl.texImage2D(`×7 (lib:pixi.js), `gl.texParameteri(`×7 (lib:pixi.js), `gl.pixelStorei(`×6 (lib:pixi.js,core), `gl.uniform1i(`×6 (lib:pixi.js), `gl.getParameter(`×5 (lib:effekseer.min.js,lib:pixi.js), `gl.texSubImage2D(`×5 (lib:pixi.js,core), `gl.uniform1iv(`×5 (lib:pixi.js), `gl.stencilOp(`×5 (lib:pixi.js,core), `gl.bindTexture(`×5 (lib:pixi.js), `gl.bindRenderbuffer(`×4 (lib:pixi.js), `gl.getProgramParameter(`×4 (lib:pixi.js), `gl.disable(`×4 (lib:pixi.js,core), `gl.enable(`×4 (lib:pixi.js,core), `gl.stencilFunc(`×4 (lib:pixi.js,core), `gl.activeTexture(`×4 (lib:pixi.js), `getContext('webgl'`×3 (lib:pixi.js), `getContext('experimental-webgl'`×3 (lib:pixi.js), `gl.bindFramebuffer(`×3 (lib:pixi.js), `gl.viewport(`×3 (lib:pixi.js,core), `gl.clear(`×3 (lib:pixi.js,core), `gl.renderbufferStorage(`×3 (lib:pixi.js), `gl.createRenderbuffer(`×3 (lib:pixi.js), `gl.framebufferRenderbuffer(`×3 (lib:pixi.js), `gl.bindVertexArray(`×3 (lib:pixi.js), `gl.bindBuffer(`×3 (lib:pixi.js), `gl.drawElements(`×3 (lib:pixi.js), `gl.getShaderParameter(`×3 (lib:pixi.js), `gl.getProgramInfoLog(`×3 (lib:pixi.js), `gl.uniformMatrix3fv(`×3 (lib:pixi.js), `gl.uniform2f(`×3 (lib:pixi.js), `gl.uniform4f(`×3 (lib:pixi.js), `gl.colorMask(`×3 (lib:pixi.js), `gl.blendFunc(`×3 (lib:pixi.js,core), `gl.createTexture(`×3 (lib:pixi.js), `getContext("webgl"`×2 (lib:effekseer.min.js,core), `gl.getContextAttributes(`×2 (lib:pixi.js), `gl.isContextLost(`×2 (lib:pixi.js), `getContext('webgl2'`×2 (lib:pixi.js), `gl.useProgram(`×2 (lib:pixi.js), `gl.framebufferTexture2D(`×2 (lib:pixi.js), `gl.drawArrays(`×2 (lib:pixi.js), `gl.createShader(`×2 (lib:pixi.js), `gl.shaderSource(`×2 (lib:pixi.js), `gl.compileShader(`×2 (lib:pixi.js), `gl.attachShader(`×2 (lib:pixi.js), `gl.getShaderInfoLog(`×2 (lib:pixi.js), `gl.getError(`×2 (lib:pixi.js), `gl.deleteProgram(`×2 (lib:pixi.js), `gl.deleteShader(`×2 (lib:pixi.js), `gl.uniform1f(`×2 (lib:pixi.js), `gl.uniform2i(`×2 (lib:pixi.js), `gl.uniform3i(`×2 (lib:pixi.js), `gl.uniform4i(`×2 (lib:pixi.js), `gl.uniformMatrix2fv(`×2 (lib:pixi.js), `gl.uniformMatrix4fv(`×2 (lib:pixi.js), `gl.uniform2iv(`×2 (lib:pixi.js), `gl.uniform3iv(`×2 (lib:pixi.js), `gl.uniform4iv(`×2 (lib:pixi.js), `gl.clearStencil(`×2 (lib:pixi.js,core) … +43
- **storage**: `localStorage`×21 (lib:localforage.min.js), `localforage`×11 (lib:localforage.min.js,core), `indexedDB`×4 (lib:localforage.min.js,core)
- **workers / threads**: `OffscreenCanvas`×9 (lib:pixi.js), `createImageBitmap`×5 (lib:pixi.js), `SharedArrayBuffer`×4 (lib:pixi.js), `Worker`×1 (lib:vorbisdecoder.js)
- **eval / Function**: `eval(`×131 (p:VisuMZ_0_CoreEngine,p:VisuMZ_1_BattleCore,p:VisuMZ_1_ElementStatusCore,p:VisuMZ_1_EventsMoveCore,…), `new Function(`×56 (lib:pixi.js,p:VisuMZ_0_CoreEngine,p:VisuMZ_1_BattleCore,p:VisuMZ_1_ElementStatusCore,…)
- **modern syntax**: `??`×285 (lib:pixi.js,p:VisuMZ_0_CoreEngine,p:VisuMZ_1_BattleCore,p:VisuMZ_1_ElementStatusCore,…), `#ff66a5;`×5 (lib:pixi.js), `?.`×5 (p:VisuMZ_0_CoreEngine,p:VisuMZ_1_BattleCore,p:VisuMZ_1_EventsMoveCore), `#ff2424;`×3 (lib:pixi.js), `#fff;`×3 (lib:pixi.js), `#ffc3dc;`×1 (lib:pixi.js), `#has(`×1 (lib:pixi.js), `#add(`×1 (lib:pixi.js), `#once(`×1 (lib:pixi.js), `#detach(`×1 (lib:pixi.js), `#x2F;`×1 (core)
- **nw.***: `Window.get`×2 (core), `App.quit`×2 (core), `App.argv`×2 (core), `gui`×1 (p:VisuMZ_0_CoreEngine)
- **fonts**: `FontManager`×14 (p:VisuMZ_1_MessageCore,core), `FontFace`×5 (p:VisuMZ_1_ItemsEquipsCore,other:js/plugins.js,core), `document.fonts`×3 (core)
- **media**: `canPlayType`×2 (core), `Video.play`×2 (core)

In `typeof X` / `window.X`: ✗ = the name is not a browser global in our Chromium (a feature probe or an NW.js/Node name).

