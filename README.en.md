# Ponko

![License](https://img.shields.io/badge/license-code_MIT_%2F_art_reserved-blue.svg) ![Release](https://img.shields.io/github/v/release/visitor257/Ponko?label=release&color=success) ![Platform](https://img.shields.io/badge/platform-Android-3DDC84?logo=android&logoColor=white) ![minSdk](https://img.shields.io/badge/minSdk-28-orange.svg) ![ABI](https://img.shields.io/badge/ABI-arm64--v8a-lightgrey.svg) ![Offline](https://img.shields.io/badge/offline-no%20telemetry-success.svg)

> The name comes from the Japanese 「ポンコツ」(ponkotsu) - "scrap heap". Not the sharpest brain, but you can swap in the best model whenever you like.

**This repository is not under a single license**: the source code is [MIT](LICENSE); the artwork
(app icon, character portrait, original drawing) is **not** covered by MIT — it stays © the author,
all rights reserved, under the terms in [NOTICE](NOTICE).

English · [中文](README.md)

An **offline-capable** Android app for local AI: chat with LLMs (**image, file and document input included**, and it can serve your phone as an API server), generate images, and tag them.

All inference runs on-device: apart from the optional in-app LoRA download, no feature needs the network.

## At a glance

| Module | In one line |
|---|---|
| **Chat** | `.litertlm` / `.gguf` dual backend; image, file and document input; separated reasoning, streaming Markdown |
| **Drawing** | stable-diffusion.cpp; text-to-image / image-to-image / reference images / multiple LoRAs with per-file weights; optional TAESD and Vulkan |
| **Video (first version)** | `generate_video()` from the same engine; text-to-video, one PNG per frame, played back in-app at the chosen fps |
| **Tagging** | Fully offline ONNX (WD14 family); tags can be sent to T2I / I2I |
| **API server** | Serves loaded models over OpenAI-compatible endpoints; chat 8080 / drawing 8081, fully independent |
| **Plugins (Ponko-EX)** | Speech synthesis and similar live in separate APKs; **JSON plugins** are the other kind - one data file that lays out a page and calls host actions |
| **Diagnostics** | One log per module, flushed per line; a crash is traceable to loading vs. the Nth render step, and the report is one tap to copy |
| **Local-first** | No telemetry, no account; no network needed except the manual LoRA download |

## Contents

- [Chat](#chat)
- [Drawing](#drawing)
- [Video generation](#video-generation)
- [JSON plugins](#json-plugins)
- [API server (use the phone as a server)](#api-server-use-the-phone-as-a-server)
- [Tagging (Tagger)](#tagging-tagger)
- [Plugins (Ponko-EX)](#plugins-ponko-ex)
- [Diagnostics](#diagnostics)
- [Permissions](#permissions)
- [Languages](#languages)
- [Building](#building)
- [Where to get models](#where-to-get-models)
- [Known limitations](#known-limitations)
- [License](#license)
- [Third-party components](#third-party-components)
- [Credits](#credits)

## Chat

Two model formats are supported:

| Format | Runtime | Highlights |
|---|---|---|
| `.litertlm` | Google LiteRT-LM | CPU / GPU / NPU backends, thinking channel, multimodal extension |
| `.gguf` | llama.cpp | Multi-threaded CPU, in-session KV prefix reuse (no re-prefill on long chats) |

- **Model management**: pick a model file from local storage; it is copied into the app's private directory and can be reused anytime. The Models/API page has a run-mode selector (CPU / GPU) on top and three sub-pages below (**Chat model / Draw model / Tagger**, swipe to switch); both the **Chat model** and **Draw model** pages split into **Model / API** sub-tabs, where each kind of model can be viewed, selected or deleted.
  - What the run mode covers: **only three paths carry GPU code** - **drawing** (Vulkan), **tagging** (NNAPI) and **`.litertlm` chat** (LiteRT-LM GPU, i.e. OpenCL / Vulkan underneath); **GGUF chat always runs on CPU** (the binding has no GPU backend). All three GPU paths have **only been verified at build time and never on a real device** - they are expected to work in theory, but whether they do depends on the phone's drivers and VRAM; if the device does not support it or init fails, the app falls back to CPU automatically and the drawing status line shows the backend actually in use
- **Multiple conversations**: create / switch / delete chats. History is persisted on-device (`sessions.json`).
- **System prompt** (since 2.0.x): edit it from the gear button on the chat page, in a bottom sheet. It is **saved per conversation**, not globally. Saving applies it to the ongoing conversation **immediately** and keeps the history, so you do not have to start a new chat; to clear it, save an empty field.
- **Separate thinking**: reasoning and answer are shown apart and collapsible; the thinking toggle works for both formats.
- **Markdown rendering**: headings, bold/italic, strikethrough, ordered/unordered lists, inline code and code blocks, quotes, dividers, tables, tappable links.
- **Streaming UX**: token-by-token output; auto-follow scrolling that pauses the moment you scroll up, with a floating "back to bottom" button; interrupt anytime, and keep typing while generating.
- **Regenerate**: one tap to rerun, and it **carries the images and files of that turn along** (restored to the attachment strip above the input box, so you can see them); a random seed keeps results from repeating.
- **Image input (multimodal)**: the "+" button left of the input box opens an upward drawer with **Take photo / Gallery**, up to 4 images per message. Images appear inline in the bubble: **tap to view fullscreen (pinch-zoom / pan / double-tap)** and **long-press** for a menu: Save to gallery / Quote (put it into the input bar) / Send to Image-to-Image / Send to Tagger
  - `.litertlm`: needs a **multimodal model** (e.g. Gemma 3n). The app probes the model and tells you right away if it has no vision input
  - `.gguf`: needs a **vision model plus its matching `mmproj` file**. Import and select the mmproj on the Models/API page, Chat model, and **pick the mmproj before loading the model**
- **File and document input**: the third item in the same "+" drawer, **File**, up to 2 per message
  - **Plain text**: `.txt` / `.md` / `.json` / `.csv` / `.log` / `.xml` / source code and similar (UTF-8 / GBK auto-detected)
  - **Documents**: `.docx` / `.pptx` / `.xlsx` / `.odt` / `.ods` / `.odp` / `.epub` / `.rtf` / `.html` / **`.pdf`** - the text is extracted (table cells as tabs, paragraphs as lines, and the page / slide / sheet count is shown on the attachment chip) and trimmed to the context budget
  - `.doc` / `.xls` / `.ppt` (legacy 97-2003 binary formats) are rejected with a clear hint to save them as `.docx` / `.xlsx` / `.pptx` or PDF
  - The text is sent **with that one message only**, never added to the history; the chip shows the file name and character count (truncation is marked)
- **Chat parameters**: on the Models/API page, Chat model, you can tune context size, max output, temperature, Top-K, Top-P, repeat penalty, thinking budget and random seed; **saved per model**, as you type. Context size and max output take effect **after reloading the model**
- **Text-only chat models can borrow the tagger to "see" an image**: when the chat model cannot see images itself (no multimodal, no mmproj) but a tagger model is loaded, the model calls the tagger on its own (it emits a `<tag>` command, the app tags the image, the tags come back as a tool result) and then answers based on them; threshold and tag count are chosen by the model, BGR/RGB follows the Tagger setting on the drawing page. Models that can see images never take this path
- **API server (use the phone as a server)**: on the Models/API page → Chat model → the top **API** sub-tab, one tap turns the **already loaded** model into an **OpenAI-compatible** endpoint (`POST /v1/chat/completions` stream or not, `GET /v1/models`, `GET /health`); phones, computers and any OpenAI client on the same network can talk to it. Optional API key, custom port, ongoing notification, survives screen-off (see the section below). **The drawing model can be exposed too** - it has a complete set of its own settings (port / key / switch) and does not affect the chat side

## Drawing

The engine is [stable-diffusion.cpp](https://github.com/leejet/stable-diffusion.cpp), reading **GGUF** Stable Diffusion models.

> The sd.cpp source lives in `app/src/main/cpp/sd/` and is compiled **on the fly** by NDK + CMake during
> the build (no prebuilt `.so` checked in), so after editing C++ you just run `assembleRelease` -
> there is no way to ship a stale native library by accident.

- **Three modes**: the parameters area is split into **Text-to-Image / Image-to-Image / Tagger** sub-pages
  - **Text to image**: enter a prompt and generate
  - **Image to image**: pick a reference photo from your gallery as the base, then use the prompt and the "denoise strength" (0.05-0.99) to restyle / change background / refine; the output size auto-aligns to the reference (multiple of 64)
  - **Tagger**: reverse an image into Danbooru-style tags (see below)
- **Reference images** (new in 2.1.0): up to two, and the model reads them alongside the prompt rather than only the prompt. **This is not the same thing as image-to-image.** An I2I starting image *becomes* the canvas - encoded, noised to the denoise strength, denoised from there - so the composition is fixed. Reference images are separate tokens appended after the canvas and held at timestep 0, clean throughout, while the canvas starts from noise: **composition stays free, and the model learns style**.
  - The card only appears when the loaded model accepts reference images. That is **asked of the engine**, not guessed from the family name - FLUX only takes them in its Kontext variants, and handing reference latents to a model that does not expect them changes the graph it was built around. Switching to a model without support clears your picks
  - Works with Krea2's `krea2_turbo_style_reference` LoRA, FLUX Kontext, Qwen-Image-Edit, Fibo 2, Longcat and MageFlow
  - ⚠ **Reference images are not resized**: whatever dimensions you give them is what they cost. A 1024×1024 reference beside a 256×256 canvas is sixteen times the canvas. Crop the reference close to your canvas size
- **Parameter defaults**: every parameter page has "Set as default" / "Restore defaults" (each asks for confirmation); Text-to-Image and Image-to-Image keep **separate default sets for LoRA on/off**, and toggling the LoRA switch applies the matching set
- **Generation history**: the Result view keeps the last 30 images of this run - browse, delete one, or clear all. **In-memory only; gone when the app is closed.**
- **Parameters**: width/height (multiples of 64), steps, CFG, seed, sampler, scheduler - all adjustable and **remembered across restarts** (prompts are not). The sampler list is now aligned 1:1 with sd.cpp (DPM++ 2M SDE / SDE B&T / LMS / Res Multistep, ...).
  - **Shift** (new in 2.1.3): timestep shift for flow-matching models. Empty means use the model's own default (Ideogram 4 / FLUX.2 Klein 1.0, Krea 2 1.15, Fibo 2.0 3.0, MOSS-Image 5.0, FLUX.3 Image Klein 6.93); filling it overrides. Only meaningful for flow models - SD1.5 / SDXL / PixArt and other epsilon-prediction ones ignore it.
  - **Sampling cache** (new in 2.2.0): reuses whole steps instead of computing them, and it is the only knob here that actually saves time. The two modes split by architecture and are **mutually exclusive**: **EasyCache** for DiT (SD3 / Flux / Qwen / Krea2 / MOSS / Fibo / H3), **UCache** for UNet (SD1.5 / SD2 / SDXL). Picking the wrong one only logs a warning and runs uncached, it does not crash. **Cache threshold** empty means the mode default (EasyCache 0.2 / UCache 1.0); higher skips more and is faster but softer.
  - **CLIP skip** (new in 2.2.0): truncates the text encoder, 1 = last layer, 2 = the one before. Empty means the model default (1 for SD1, 2 for SD2 / SDXL). **Only affects SD1.5 / SD2 / SDXL** - T5 and LLM encoders have no such concept and ignore it.
- **Dark mode**: a three-position slider (**Light / Follow system / Dark**) in the Settings section of the About page; remembered across restarts and applied in place (no app restart - loaded models and chats are kept). Page background, cards, inputs, buttons, dialogs, the status bar and the navigation bar all follow it.
- **LoRA**: one-tap in-app download of LCM-LoRA (official HuggingFace / hf-mirror), cutting 20 steps down to 4-8. You can also **import a local LoRA** (a single `.safetensors`).
  - **Several at once** (new in 2.1.2): the list on the models page is multi-select - tap to add or remove, and each ticked entry shows its own weight. The txt2img and img2img parameter cards grow **one weight field per selected LoRA**, each independent; both pages edit the same values and re-sync when you switch between them
  - Caution: weights do not simply add up. Two at 1.0 usually fight each other - muddy detail, styles cancelling - so drop each to 0.5-0.8. Every extra file also costs memory and load time
  - A weight of 0 means that LoRA is skipped before it reaches the engine, so the file is not loaded at all
- **Model import**: two ways - **single file** (one `.gguf`: all-in-one builds of SD1.x/2, SDXL, SD3/3.5, Flux, Qwen-Image, ...) and **multi-file** (fill in the slots for a family: SD3/3.5, Flux, Qwen-Image, HiDream, PixArt, MOSS-Image, video models, ...). For multi-file, pick the type (family) and the main model first, then add the companion files one by one under "Model slots"; each model set keeps its files in its own folder and can be selected / long-pressed to delete in the list
  - **PixArt** (new in 2.1.0) is multi-file with three slots: diffusion model + **T5-XXL** + VAE. It uses **no CLIP at all** - `caption_channels` 4096 is T5-XXL's hidden size. The original diffusers export works as-is (`PixArt-alpha/PixArt-Sigma-XL-2-256x256`); no renaming first
  - **MOSS-Image** (new in 2.1.0) is multi-file with four slots: diffusion model + LLM encoder + VAE + **Tokenizer JSON**. That last slot is new in 2.1.0 and only takes a `.json` - MOSS (with Lens and PiD) has no built-in tokenizer fallback and refuses to load without one
  - **MiniMax-H3-Image / P-H3-Image** (new in 2.2.0) is multi-file with three required slots: diffusion model + **Qwen3-VL** encoder + **Sol-H3 VAE**. The engine picks between the two variants itself, so there is nothing to choose: a Qwen3-VL-**32B** encoder is enough on its own, while a Qwen3-VL-**4B** encoder needs the P-H3-Image **text connector** as well (the "Text connector" slot) - without it sd.cpp says so explicitly. It needs **no** external `tokenizer.json` (there is a built-in vocabulary fallback), reference images use the `qwen` preset, and the defaults are Euler + Discrete at shift 1.0. Note that H3's **video** capability is not part of this lineage - these two versions produce a single image
  - **SDXL is single-file only**: upstream sd.cpp only recognizes SDXL when the second text encoder sits in the same file as the main model, so a split unet + CLIP-L/CLIP-G SDXL fails to load - use a single-file SDXL (quantized single files around 2.5 GB exist)
  - Multi-file is really meant for families that upstream ships split apart: Flux, SD3.5, Qwen-Image, MOSS-Image and friends; the smallest set for those is 8 GB+. **8 GB does not mean it will not run** - whether it runs depends on your device (see [Known limitations](#known-limitations)).
- **GPU acceleration (optional; build-time-verified only, not tested on a real device)**: switch the run mode to **GPU** on the Models/API page and drawing uses the device's Vulkan backend (both text-to-image and image-to-image); if the device has no Vulkan or init fails it **falls back to CPU automatically**, and the backend actually in use is shown in the drawing status line
- **TAESD speed-up (optional)**: attach TAESD weights to it under **"Model slots"** on the drawing-model page (fill it in to enable, clear it to disable). It swaps VAE encoding/decoding for a tiny autoencoder, making the final step of CPU generation much faster at the cost of slightly different detail
- **Inference thread count (global)**: the About page -> "Settings" has a **CPU thread count** field (shown as "input / max"; **the max is the device's real available core count**; **values above it are clamped down and 0 becomes 1**) that governs **all CPU inference** - drawing (stable-diffusion.cpp), chat GGUF (llama.cpp) and tagging (ONNX Runtime) share the same value; it applies the **next time a model is loaded**. (Chat `.litertlm` runs on Google LiteRT-LM, which exposes no thread-count parameter and is therefore not affected.)
- **Remaining-time unit (global)**: while drawing, the progress line reports how long is left; pick **seconds / minutes** under the About page -> "Settings" -> "Remaining time" (**seconds by default**). The estimate extrapolates from the average time per step since the first step; the text encoding before it is excluded (it is not proportional to steps and would inflate the number)
- **Draw from chat**: when both a chat model and a draw model are loaded, just say "draw me ..." and the draw model is invoked.
- **Drawing API (optional)**: exposes the loaded drawing model as an OpenAI-compatible `/v1/images/generations` endpoint for clients on the same network; off by default, toggled on the Models/API page -> Draw model -> API tab (see the API server section)
- The "Parameters" / "Result" views can be swiped left/right; save images to the gallery from the Result view.

## Video generation

The other pipeline of the same engine: sd.cpp's `generate_video()`. Models still come in through Draw -> Models -> Import (type "Video (Wan / LTX-V ...)", slots diffusion + vae required, t5xxl / clip_vision / audio_vae as the model needs), but **frames are produced in Ponko-EX -> JSON plugins -> Video**, not on the drawing page.

- Pick a model set and **load** it first (video models are 10-20 GB and take minutes); subsequent prompts do not pay the load cost again
- Parameters: prompt / negative / frames / fps / width / height / steps / cfg / sampler / scheduler / seed
- Every frame is written as a PNG under the app-private `draw/videos/<timestamp>/`; the result tab plays them at the fps you set, with a scrubber, and a preview image updates each sampling step while it runs
- Two-stage progress: loading percentage, then "step N/M - X s elapsed - ~Y s left"; Stop exits before the next sampling step

**Limits of this version** (spelled out so nobody downloads 20 GB on a wrong assumption): **text-to-video only** (no first/last frame, no reference video); the output is a **PNG sequence, not mp4** (no encoder in the app); audio tracks are dropped; one job at a time; leaving the page frees the model context (tens of GB of mapping - keeping it alive next to an image model kills an 8 GB phone). Which models work depends on what sd.cpp recognises at its 2026-11-13 snapshot - HunyuanVideo 1.0 / Wan 2.x / LTX-V / MiniMax-H3 are in; **HunyuanVideo 1.5 uses a different architecture than the loader probes for and is unverified**.

## JSON plugins

The other kind of plugin, next to Ponko-EX (separate APK + AIDL): **one `.json` file** describing the page layout and which host action each button calls. No code, no process, no signing. They live in `filesDir/json-plugins/`; "Import JSON" in the plugins tab copies one in through the system file picker.

- The video page above is itself a JSON plugin; it ships in the APK and is unpacked on first run, so there is a template to copy
- Controls: text / sections / switch / slider / choice / single- and multi-line text / buttons / progress / status row / log box / image / tab pages / rows and groups / dividers, plus two host-provided ones: **model-set picker** and **frame player**
- Actions: `host.video`, `host.cancel`, `host.video.load`, `host.video.unload`; for Ponko-EX plugins `plugin.set` / `plugin.invoke` / `plugin.engine` / `plugin.synthesize`
- The only variable is `$ui.<key>`; **one action = one call**, the file never describes a data flow and the host never writes back to it (control values are stored per plugin id in preferences)
- Unknown control types and unknown host actions are shown on the page rather than failing silently

## API server (use the phone as a server)

Serves the **already loaded** chat model over an OpenAI-compatible HTTP API, so other devices can use ready-made clients while the phone does the inference.

> **Chat and drawing are two separate things**, each with its own port, key, switch and stats
> (defaults 8080 / 8081). You can run either one, or both. They differ in who they serve, how much
> they cost and how much they expose - one image pins the CPU for tens of seconds and usually
> belongs on a trusted network only, while the chat endpoint is what you connect to daily.
> They **share a single foreground service and one notification** (a foreground service only exists
> to keep the process alive; two of them would just mean two persistent notifications).

- **How to start**: Models/API page → Chat model → switch the top **Model / API** tabs to **API** → tap "Start service". **Starting the service does not require a model to be loaded** - the service just opens the HTTP port; with no chat model the chat endpoint returns 503 (that one endpoint only), and it becomes usable as soon as a model is loaded
- **Endpoints**
  | Method | Path | Notes |
  |---|---|---|
  | POST | `/v1/chat/completions` | Chat; `"stream": true` switches to SSE (`data: {...}` chunks + `data: [DONE]`) |
  | GET | `/v1/models` | The loaded model, in OpenAI format |
  | GET | `/health` | Liveness: model name / ready / busy |
- **Client settings**: Base URL = `http://<phone-lan-ip>:8080/v1` (the app shows the address, tap it to copy), API key = the one you set (if you set none, clients still usually require a non-empty value - anything works)
- **Port and key**: port defaults to **8080** (changeable - that service is restarted for you so it applies right away). The API key is **optional** - leaving it unset means no check at all
- **How it runs**: a foreground service (`specialUse`, avoiding the 6-hour limit Android 15+ puts on `dataSync`) with an ongoing notification and a WifiLock, so it keeps serving in the background and with the screen off; the notification has a Stop action
- **One request at a time**: a local model cannot run concurrently, so a busy server answers 429 (the standard rate-limit semantic); clients just retry
- **Context reuse**: clients resend the whole history each turn; the server recognises "same history + new question" and continues the existing session (for gguf it is llama.cpp's KV reuse) instead of recomputing from scratch

### Drawing API (`/v1/images/generations`)

Serves the **already loaded** drawing model over an OpenAI-compatible text-to-image endpoint, so a client can render an image on the phone from a single prompt.
**It is a separate service**: its own port (default **8081**), its own key and its own switch, fully independent of the chat API.

- **How to enable**: Models/API page -> Draw model -> switch the top **Model / API** tabs to **API** -> tap "Start service". No need to go to the Chat model page
- **Off by default**: one image takes tens of seconds to minutes and pins the CPU, so it is not reachable from the network unless you ask for it
- **Client settings**: Base URL = `http://<phone-lan-ip>:8081/v1` (**note the different port**; the app shows both addresses and copies on tap)
- **Request**: `{"prompt": "..."}` is enough. Optional `n` (1-4), `size` (e.g. `"512x512"`), `seed`, `steps`, `cfg_scale`, `negative_prompt`; **anything you do not send comes from the drawing page's current settings** (steps / CFG / size / sampler / scheduler / LoRA)
- **Response**: `{"created": ..., "data": [{"b64_json": "..."}]}` - only `response_format=b64_json` is supported, as this server has no public URL to serve images from
- **Custom sampling schedule (`sigmas`)**: add `sigmas: [floats]` to the request and the scheduler is **skipped entirely** - sampling follows your table, and the step count comes from the table (`length - 1`), ignoring `steps`. The companion `POST /v1/sigmas` returns the table sd.cpp would use for the current settings (`{"sigmas":[...],"steps":N}`; accepts `steps` / `scheduler` / `width` / `height`), so a client can fetch it, trim a step off, and send it back - that is how variants like "trailing" are built, without the host knowing any sampler name

- **Security**: the server listens on **every** network interface of the phone, including public ones. Without an API key, anyone who can reach the address can use your model and battery - **exposing it to the internet is your call** (set a key, or keep it on a trusted network)

## Tagging (Tagger)

- **On-device** image-to-tags: import a Danbooru-style ONNX tagger (`.onnx`, e.g. WD14) plus its matching tag list (`selected_tags.csv`) - nothing is bundled or downloaded
- The "Tagger" page: pick an image → set threshold (default 0.35) / max tags (default 40) / **channel order** (BGR by default) → get tags
  - "Channel order" exists for different preprocessing: the official WD-family pipeline is BGR; a few re-exported models baked BGR into their weights, so those need RGB (switch it if colours / hair colour come out wrong)
- Send the tags to **Text-to-Image / Image-to-Image** (with a confirmation prompt); from the Result view you can also send a generated image to **Image-to-Image** or to **Tagger**
- Multiple taggers / tag lists can be switched from the list on the Models/API page; "Load / Unload tagger" loads on demand and frees memory when you are done
- A loaded tagger can also be called as a **tool by chat models that cannot see images** (the model emits a `<tag>` command, the app tags the image, the tags are sent back and the model answers from them) - see the Chat section
- Backend follows the Models/API page run mode: CPU, or NNAPI when GPU is selected

## Plugins (Ponko-EX)

Ponko itself is "local inference plus a host UI". **The specific capability** — speech
synthesis, speech recognition, image generation and so on — **can be supplied by a
plugin** instead of being stuffed into the main APK, so different needs can grow
separately while the core stays small.

- A plugin is a **separate APK**. Install it, then open the fourth tab **Ponko-EX**,
  hit "Enable" and then "Open"
- A plugin runs in **its own process**: if it crashes Ponko survives, but avoid
  force-stopping it mid-inference
- Official samples and the development repo:
  [**visitor257/Ponko-EX**](https://github.com/visitor257/Ponko-EX)

> **That is one place to get plugins, not the only one.** The protocol is public and
> anyone can write a plugin. Plugins built by other people work just as well, as long
> as they follow the protocol and are signed consistently (see below).
> Ponko-EX is primarily the **development and documentation** repo (a bilingual plugin
> guide plus official samples), and it doubles as a starting point for your own plugin.

### The one hard constraint: same signing key

**A plugin must be signed with the same key as Ponko**, or Android refuses the
connection (`SecurityException`). This is Android's signature-level permission
mechanism, not a lock Ponko added — the benefit is that **no other app can impersonate
a plugin** and read your models and input.

So a third-party plugin usually has to be **re-signed by you** before it will install.
When signatures differ, the Ponko-EX page states exactly why
("Signature mismatch: Ponko=…, plugin=…") instead of leaving you guessing.

### Writing your own

See the [Ponko-EX plugin guide](https://github.com/visitor257/Ponko-EX/blob/main/doc/plugin-guide.en.md):
capability declarations, the UI schema (the host renders it, the plugin only supplies
data), the AIDL protocol, localisation, and a release checklist. Host/SDK version
compatibility is checked **in both directions** (a newer or older plugin is flagged,
but both keep working).

## Diagnostics

When something goes wrong you need **no adb and no root**: tap "Diagnostics" on the
Models page and the dialog holds the whole report. One "Copy report" button, paste it
into the issue.

The report carries version, device, Android release, ABI, memory (see below), free
disk, **every imported drawing model file with its size**, then the tail of each
module's log.

### Four modules, four files

Deliberately not one big file. The modules differ widely in how private their content
is, and a single file can only follow the strictest rule — so the case worth
reproducing is the one that gets dropped.

| Module | File | Records | Prompt |
|---|---|---|---|
| Drawing | `logs/draw.log` | load stages, slot names + sizes, render params, **every step**, timings | first 80 chars + total length |
| Chat | `logs/chat.log` | backend, message count, char count, role spread, timings | **length only, never content** |
| Tagging | `logs/tagger.log` | onnx/csv names + sizes, tag count, input size, timings | — |
| Plugins | `logs/plugin.log` | every bind attempt, failure reason incl. both signing fingerprints | — |

Chat records length and nothing else on purpose: what you type there is yours, and
diagnosing "why is it slow / why did it die" does not need the words.

### Crashes are traceable too

Every line is **flushed as written**, because the failures worth catching are mostly
native (a C++ abort, or being killed by the low-memory killer). Those never reach
Java's uncaught-exception handler — the process simply vanishes, and anything still in
a buffer is gone.

Two **marker files** exist alongside; if one is present, the previous run never reached
its normal ending:

| File | Meaning |
|---|---|
| `draw/.loadstage` | died while **loading the model** |
| `draw/.genstage` | died while **rendering** |

The Models page turns either into a notice on the next launch, and the two say
different things: a load death is usually "this model won't open", a render death is
usually "the weights do not fit in memory" (smaller quantization, smaller model, lower
resolution).

> Why they are separate: with mmap, a large model (Flux, SD3.5-Large) **loads
> successfully** — mmap is lazy and only reads metadata — and dies on the first render
> when the weights are actually faulted in. Trusting the load log alone would conclude
> "loading was fine".

### On "available memory"

The report prints `availMem` and `java heap max` as two separate lines. Do not confuse
them:

- **`availMem`** — what the system can still give this process; **this is what bounds
  model weights**
- **`java heap max`** — the Dalvik/ART heap cap, a few hundred MB, **unrelated to
  whether a model fits**

"But my phone has 16GB" usually compares total device RAM against the weight sizes.
The system itself takes a substantial share of that, and large models run to GB-scale weights.
The report puts all three figures side by side so the gap is visible.

### Logs are not translated

Log text is **fixed English and does not follow the system language**; UI strings are
the bilingual part.

The reason is that a log is evidence: if a Chinese device wrote "设备：…" and an English
one "device: …", two reports of the same failure could not be grepped against each
other.

## Permissions

Taking a photo, picking an image and saving to the gallery require **no storage access permission at all**; apart from the entries below the app declares no other permissions.

| What | Permission | Why |
| --- | --- | --- |
| Take photo | **No `CAMERA`** | Uses `ACTION_IMAGE_CAPTURE`, delegating to the system camera app: the photo is taken there and only the result comes back. Declaring `CAMERA` without holding the grant would actually make this throw `SecurityException`, so it is intentionally left undeclared |
| Pick an image (gallery / files) | **No storage read permission** | Uses the system file picker `ACTION_GET_CONTENT`: the app only receives a temporary read grant for the **single file the user taps** (`content://`), not for storage as a whole - hence no `READ_MEDIA_IMAGES` / `READ_EXTERNAL_STORAGE` |
| Save an image to the gallery | **Not needed on Android 10+** | Writes through `MediaStore` into the app's own media entry, which the platform allows without a permission |
| Save an image / take a photo | **Needed on Android 9 and below** | These need `WRITE_EXTERNAL_STORAGE` (declared with `maxSdkVersion="28"`, so it only applies on Android 9 or older), and the app **only prompts on Android 9, at the first save/photo**; on Android 10+ it is never requested |
| Downloading LoRA | `INTERNET`, `ACCESS_NETWORK_STATE` | Used only by the manual LCM-LoRA download (HuggingFace / hf-mirror) on the LoRA card. **No download, no network** - everything else needs no network |
| Models / chats / images | **No permission** | Everything lives in the app's private directory (`filesDir/`), the app sandbox |
| **API server** (optional, off by default) | `FOREGROUND_SERVICE`, `FOREGROUND_SERVICE_SPECIAL_USE`, `POST_NOTIFICATIONS`, `WAKE_LOCK`, `ACCESS_WIFI_STATE`, `CHANGE_WIFI_STATE` | Used only while the API server runs: a persistent foreground service (`specialUse`) + an ongoing notification + a WifiLock (survives screen-off). **Unused entirely when the feature is off**; denying notification access does not stop the service, it only hides the ongoing notification |

- The `content://` grant returned by the camera or gallery is **temporary**, so imported files are copied into the private directory right away (this is why picking a model copies it)
- The `IMAGE_CAPTURE` entry under `<queries>` is an Android 11+ package-visibility declaration, not a permission
- No location, contacts or microphone permission is requested; **`POST_NOTIFICATIONS` and the foreground-service permissions are only used while the API server is on**

## Languages

All UI strings are externalized (`res/values` = English, `res/values-zh` = Chinese) and **follow the system language** automatically - no setting needed.
**The plugin page is included**, including plugin-supplied text; the host also passes
its current language to plugins as `hostLocaleTag`, so a plugin may use it — though
simply following Android's own resource fallback is already enough.

**Logs are the exception: fixed English, never routed through resources.** They are
evidence, not UI — see [Diagnostics](#diagnostics).

The fifth tab is an **About** page with two collapsible sections: **Settings** (the three-position theme slider: Light / Follow system / Dark) and **About** (version and install time, app intro, notes on the thinking mode, license and third-party component list, author and project link).

## Building

Requires JDK 17 + Android SDK (compileSdk 36) + **NDK 27.3** + **CMake 3.31.6**.

```bash
gradle assembleRelease
# Output: app/build/outputs/apk/release/app-release-unsigned.apk (unsigned)
```

Signing and delivery scripts are in `tools/`:

```powershell
# Sign with the keystore (v1 + v2 + v3)
# Passwords are not in the script: it reads keystore.properties at the project root (gitignored), or PONKO_KS_PASS
powershell -ExecutionPolicy Bypass -File tools/sign-apk.ps1 -Apk app\build\outputs\apk\release\app-release-unsigned.apk
# All-in-one: build + sign + copy to share + upload
powershell -File tools/build-release.ps1
```

- `minSdk 28` / `targetSdk 36`, **arm64-v8a only** (native library constraint; a real device is required, emulators won't run it)
- The first full compile of sd.cpp + ggml is the slow one (it scales with core count); with C++ unchanged, incremental builds are quick
- Main dependencies: `com.google.ai.edge.litertlm:litertlm-android:0.17.0`, `net.ladenthin:llama-android:5.1.0`, `com.microsoft.onnxruntime:onnxruntime-android:1.22.0`, `com.tom-roush:pdfbox-android:2.0.27.0`, `io.noties.markwon:*:4.6.2`
- Built by CMake: `libstable-diffusion.so` (sd.cpp itself), `libponko_sd.so` (JNI bridge)
- The Vulkan backend (optional GPU drawing) needs **no Vulkan SDK**: `glslc` and the SPIRV headers come from the NDK, plus a **host compiler** to build the shader generator (MSVC on Windows - `tools/build-release.ps1` loads the `vcvars64` environment for you)

## Where to get models

- `.litertlm`: the `litert-community` / `google` organizations on HuggingFace (Gemma family, etc.)
- `.gguf` (chat): any GGUF quantized model on HuggingFace; on a phone CPU, **1B-3B at Q4** is recommended
- `.gguf` (drawing): SD1.5-family models in stable-diffusion.cpp format (e.g. Anything V5)
- **TAESD** (optional): `diffusion_pytorch_model.safetensors` from `madebyollin/taesd` (~10 MB). The file **must contain both the encoder and the decoder** - decoder-only files (e.g. ComfyUI's taesd_decoder.pth) are rejected outright, because img2img needs the encoder
- **PixArt** (Sigma / Alpha, multi-file): the `transformer/` from `PixArt-alpha/PixArt-Sigma-XL-2-256x256` as the diffusion model, `t5-v1_1-xxl-encoder-Q3_K_S.gguf` as the text encoder, plus a VAE. **Sigma takes the SDXL VAE** (scale 0.13025); Alpha-512 takes the SD1.5 one (0.18215). ⚠ Those two VAE files are 319.1 MB and 319.2 MB, so size will not tell you which you have, and the wrong one gives wrong colours
- **MOSS-Image** (multi-file): `diffusion_models/moss_image_sft_int8_convrot.safetensors`, `vae/flux2-vae_small.safetensors` and `text_encoders/qwen3.5_9b_*` from `Comfy-Org/MOSS-Image`, plus **Qwen3.5's `tokenizer.json`** (not the Qwen3-VL one). A 2-bit GGUF encoder works and is far kinder to memory than the 7 GB w4a8: `UD-IQ2_XXS` from `unsloth/Qwen3.5-9B-GGUF`, about 3 GB. Smallest complete set is around **12 GB**
- **LoRA**: `lcm-lora-sdv1-5.safetensors` (~130 MB), downloadable in-app; a local `.safetensors` can also be imported directly
- **Tagger**: the `.onnx` of a Danbooru-style tagger plus its matching tag-list CSV (the two must go together; e.g. WD14's `wd-v1-4-swinv2-tagger-v2` and `selected_tags.csv`)

## Known limitations

- Chat context defaults to 4096 tokens (adjustable on the Models/API page; on the LiteRT-LM side it cannot exceed the limit built into the model); beyond that it relies on llama.cpp's context-shift sliding window
- The GGUF chat path currently uses CPU only (the binding used does not include GPU backends)
- "Disable thinking" depends on the model's own chat template; some models may still emit reasoning
- Drawing is CPU-only by default, and 512×512 is noticeably slower than 256×256. Switch the run mode to GPU to try Vulkan acceleration; devices without it fall back to CPU (the backend in use is shown in the drawing status line). **Per-step cost varies a lot by architecture** - parameter count, whether it predicts flow, and the size of the text encoder all matter, so do not extrapolate one model's speed to another
- **GPU support is "theoretical" for now and NOT verified on a real device**: only drawing (Vulkan), tagging (NNAPI) and `.litertlm` chat carry GPU code, and all three have only been verified at build time - none of them has been tested on an actual phone. When the driver is unstable or the VRAM is too small the app falls back to CPU automatically (the drawing status line shows the backend in use); GGUF chat has no GPU backend at all and is CPU-only
- The quantization level is baked into the model file; the app only reads and displays it, never converts
- **Whether a large model runs depends on your device, not on the model's size.** Weights exceeding available memory does not predict a crash: mmap is lazy and segmented compute is on, so the peak sits far below the weight total. **The only reliable test is to run it on your own machine** - do not draw conclusions from measurements taken on someone else's phone
- **⚠ How long a render takes depends on your device; do not copy numbers from elsewhere.** The same model can differ several-fold in per-step cost across SoC, memory bandwidth, thermals and thread count. If it is too slow, lower the resolution or the step count, or use a smaller quantization
- **What does crash is "weights plus activations genuinely do not fit"**: the usual symptom is **loading succeeds, then it dies while rendering** (loading succeeds because mmap is lazy, so the weights are not resident yet). Those crashes land in the [diagnostics log](#diagnostics), where model sizes sit next to `availMem` and the shortfall is visible at a glance
- **Not yet verified**: PixArt **Alpha** (the 512 variant) has never been tested, only Sigma; MOSS has never been run at its recommended CFG - the 42 minutes above is 256×256 at CFG 1.0, and negative prompts have not been exercised at all; **MiniMax-H3-Image / P-H3-Image (2.2.0)** does run on a 15.6 GB phone (Qwen3-VL-**4B** encoder + Sol-H3 VAE, 13.4 GB of weights) and produces a clean image at 512×512 in 6 steps, but it takes about **25 minutes per image** - the weights do not fit in RAM, so the diffusion phase keeps reading from storage. Slow, not broken. The 32B encoder tier has not been tried and will not fit on a normal phone
- **Sampling cache and CLIP skip** (2.2.0) were only checked statically and built - **image quality has not been compared on a device**. Try one image at the default threshold, and lower the threshold if the result looks noticeably soft
- The drawing native library is built with `-march=armv8.2-a+dotprod+fp16`, requiring a 64-bit ARM device from 2019 or later
- Tagging supports Danbooru-style ONNX taggers (WD14 and its derivatives; the tag list must be in `tag_id,name,category,count` format); the `.onnx` and the tag-list CSV must be imported as a matching pair
- If tagging looks wrong (e.g. wrong colours or hair colour), try switching the **channel order** (BGR / RGB): BGR is the official WD-family preprocessing, but a few re-exported models already baked BGR into their weights and need RGB; threshold and tag count also change the output a lot
- The tagger model is loaded lazily on first use (it holds hundreds of MB of memory) and can be unloaded manually from the Models/API page
- On **Android 9**, saving to the gallery / taking a photo requires the storage permission (prompted on first use); denying it makes those actions fail (Android 10+ is unaffected)
- Image input is capped at 4 images and 2 files per message; a `.gguf` vision model must be paired with its matching `mmproj`, selected before the model is loaded
- File input accepts plain text and the common document formats (`.docx` / `.pptx` / `.xlsx` / `.odt` / `.ods` / `.odp` / `.epub` / `.rtf` / `.html` / `.pdf`); `.doc` / `.xls` / `.ppt` have to be re-saved first; scanned (image-only) PDFs yield no text; binary files are rejected; per-file size cap (4 MB for plain text, 48 MB for documents); the text is trimmed to the context budget (about a quarter of the context by default)
- TAESD is an optional speed-up and **not lossless**: it replaces VAE encoding/decoding, so output differs from the standard VAE; `.safetensors` / `.gguf` only
- The CPU thread count is a **global setting**; changes apply the **next time a model is loaded** (drawing / chat GGUF / tagging all hand the thread count to native at load time). Chat `.litertlm` is not affected (LiteRT-LM has no such parameter)
- API server: **chat and drawing are fully independent** (own port / key / switch, defaults 8080 and 8081) sharing one foreground service and one notification; **starting a service does not require a model to be loaded** (the affected endpoint returns 503 until one is); the API only serves what is loaded; one request at a time; port / key changes restart that service automatically; with **no API key set there is no check at all**, so exposing it publicly is at your own risk
- The drawing endpoint is **text-to-image only** (no image-to-image), supports only `response_format=b64_json`, and once started a request cannot be cancelled midway (it finishes the current image, even if the client disconnects); while the app itself is generating the endpoint returns 429, and while the API is generating the app tells you to wait (one drawing engine, no concurrency)
- When the context does not fit, older turns and file text are trimmed automatically; if it still does not fit, the app tells you what to do: start a new chat, send a shorter file, or drop some old turns

## License

- **Code**: [MIT](LICENSE)
- **Artwork** (app icon, character portrait, original drawing): © the author, all rights reserved, **not covered by the MIT license** - see [NOTICE](NOTICE)

  In short: you may run it, build it from source for your own use, and keep it in a fork
  (publishing the source, not builds); non-commercial writing that introduces or reviews the
  project may show the artwork unmodified with credit. You may **not** distribute a build that
  contains it — no APK, AAB or archive, not to a store, not even for free — and you may not
  modify it, build derivative work from it, or extract and redistribute it on its own.
- **Third-party components**: distributed under their own licenses - see [NOTICE](NOTICE) for the full list

## Third-party components

| Component | License | Distributed as |
| --- | --- | --- |
| [stable-diffusion.cpp](https://github.com/leejet/stable-diffusion.cpp) | MIT | source in this repo (`app/src/main/cpp/sd/`) |
| [ggml](https://github.com/ggerganov/ggml) (also carries contributed files from Intel / Codeplay / Arm / Mozilla) | MIT / Apache-2.0 | source in this repo (`app/src/main/cpp/sd/ggml/`) |
| [Vulkan-Hpp](https://github.com/KhronosGroup/Vulkan-Hpp) / [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) | Apache-2.0 OR MIT | source in this repo (`app/src/main/cpp/thirdparty/include/`, needed by the Vulkan backend) |
| Third-party files bundled with sd.cpp (stb / json.hpp / httplib / miniz / zip / darts_clone) | Public Domain / MIT / BSD-3-Clause | source in this repo (`app/src/main/cpp/sd/thirdparty/`) |
| [LiteRT-LM](https://github.com/google-ai-edge/LiteRT-LM) | Apache-2.0 | Gradle dependency |
| [llama.cpp](https://github.com/ggerganov/llama.cpp) (via java-llama.cpp binding) | MIT | Gradle dependency |
| [Markwon](https://github.com/noties/Markwon) | Apache-2.0 | Gradle dependency |
| [PDFBox-Android](https://github.com/TomRoush/PdfBox-Android) | Apache-2.0 | Gradle dependency (PDF text extraction) |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) | MIT | Gradle dependency (Tagger) |
| Kotlin / kotlin-reflect / kotlinx.coroutines / AndroidX | Apache-2.0 | Gradle dependency |
| [commonmark-java](https://github.com/commonmark/commonmark-java) (via Markwon) | BSD-2-Clause | Gradle transitive dependency |
| [Jackson](https://github.com/FasterXML/jackson) (via the llama.cpp binding) | Apache-2.0 | Gradle transitive dependency |
| [Gson](https://github.com/google/gson) (via LiteRT-LM) | Apache-2.0 | Gradle transitive dependency |
| [SLF4J API](https://www.slf4j.org/) (via the llama.cpp binding) | MIT | Gradle transitive dependency |
| FastDoubleParser / Schubfach (bundled in Jackson) | MIT / Boost-1.0 | shipped inside Jackson (`META-INF/*-LICENSE`) |
| Annotation-only libs (jspecify / checker-qual / error_prone_annotations / JetBrains annotations) | Apache-2.0 / MIT | Gradle transitive dependency (annotations only, no runtime code) |
| Statically linked into LiteRT-LM's native library (LiteRT / TFLite, XNNPACK, sentencepiece, HF tokenizers, re2, Abseil, cpuinfo, protobuf, flatbuffers, zlib) | Apache-2.0 / BSD-3-Clause / BSD-2-Clause / zlib | built into `liblitertlm_jni.so` |
| Statically linked into ONNX Runtime's native library (XNNPACK, protobuf, ONNX, Abseil, flatbuffers, re2, cpuinfo, ...) | Apache-2.0 / BSD-3-Clause / BSD-2-Clause | built into `libonnxruntime.so` |
| LLVM libc++ / libomp (from the Android NDK) | Apache-2.0 with LLVM Exceptions | `app/src/main/jniLibs/` |

> The bundled stable-diffusion.cpp source has unused tokenizer vocabularies trimmed (CLIP only) to keep the repo small.
> This project contains **no model weights**; the drawing model (SD1.5 GGUF), chat models (`.litertlm` / `.gguf`), LoRA and the tagging assets (`.onnx` + `selected_tags.csv`) are supplied by the user.
> ONNX Runtime bundles additional third-party components; see [licenses/onnxruntime-ThirdPartyNotices.txt](licenses/onnxruntime-ThirdPartyNotices.txt).
> commonmark / Jackson / Gson / SLF4J are **transitive dependencies** pulled in automatically by Markwon, the llama.cpp binding, and LiteRT-LM.
> Components statically linked into the third-party native libraries (XNNPACK, protobuf, re2, cpuinfo, zlib, ...) and the full license texts are in [licenses/](licenses/) and [NOTICE](NOTICE).

## Credits

- [LiteRT-LM](https://github.com/google-ai-edge/LiteRT-LM) (Google)
- [java-llama.cpp](https://github.com/kherud/java-llama.cpp) / llama.cpp
- [stable-diffusion.cpp](https://github.com/leejet/stable-diffusion.cpp)
- [ggml](https://github.com/ggerganov/ggml)
- [ONNX Runtime](https://github.com/microsoft/onnxruntime) (Microsoft)
- [Markwon](https://github.com/noties/Markwon)
- [commonmark-java](https://github.com/commonmark/commonmark-java)
