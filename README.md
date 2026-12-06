# Ponko

![License](https://img.shields.io/badge/license-code_MIT_%2F_art_reserved-blue.svg) ![Release](https://img.shields.io/github/v/release/visitor257/Ponko?label=release&color=success) ![Platform](https://img.shields.io/badge/platform-Android-3DDC84?logo=android&logoColor=white) ![minSdk](https://img.shields.io/badge/minSdk-28-orange.svg) ![ABI](https://img.shields.io/badge/ABI-arm64--v8a-lightgrey.svg) ![Offline](https://img.shields.io/badge/offline-no%20telemetry-success.svg)

> 名字来自日语「ポンコツ」(ponkotsu)——破铜烂铁。脑子不中用，但可以随时换成最好的模型。

**本仓库不是单一许可证**：源码是 [MIT](LICENSE)；美术资源（应用图标、角色立绘、原始画稿）不适用 MIT，
版权归作者所有、保留所有权利，条款见 [NOTICE](NOTICE)。

[English](README.en.md) · 中文

一个**能够离线运行**的 Android 本地 AI App：聊大语言模型（**支持发图片、发文件与文档**，还能把手机当 API 服务器）、画图、给图片反推标签。

模型推理全部在本机完成：除了「手动下载 LoRA」，其余功能都不需要联网。

## 特性速览

| 模块 | 一句话 |
|---|---|
| **对话** | `.litertlm` / `.gguf` 双后端；可发图片、文件与文档；思考分离、流式 Markdown |
| **绘图** | stable-diffusion.cpp；文生图 / 图生图 / 参考图 / 多 LoRA（各自权重）；可选 TAESD 与 Vulkan |
| **视频（第一版）** | 同一个引擎的 `generate_video()`；文生视频，逐帧写成 PNG，页面内按帧率轮播 |
| **打标** | 本机离线 ONNX（WD14 系）；标签可发送至文生图 / 图生图 |
| **API 服务端** | 把已加载的模型开放成 OpenAI 兼容接口；对话 8080 / 绘图 8081，两套独立 |
| **插件（Ponko-EX）** | 语音合成等能力由独立 APK 提供；另有 **JSON 插件**——一份数据文件就能排一页并调用宿主动作 |
| **诊断日志** | 按模块分文件、每行落盘；崩溃能定位到「加载」还是「出图第几步」，一键复制报告 |
| **本地优先** | 无遥测、无账号；除手动下载 LoRA 外全程无需联网 |

## 目录

- [对话](#对话)
- [绘图](#绘图)
- [视频生成](#视频生成)
- [JSON 插件](#json-插件)
- [API 服务端（把手机当服务器）](#api-服务端把手机当服务器)
- [打标（Tagger）](#打标tagger)
- [插件（Ponko-EX）](#插件ponko-ex)
- [诊断日志](#诊断日志)
- [权限](#权限)
- [多语言](#多语言)
- [构建](#构建)
- [模型从哪来](#模型从哪来)
- [已知限制](#已知限制)
- [许可](#许可)
- [第三方组件](#第三方组件)
- [致谢](#致谢)

## 对话

支持两种模型格式：

| 格式 | 运行时 | 特性 |
|---|---|---|
| `.litertlm` | Google LiteRT-LM | CPU / GPU / NPU 后端、思考通道、多模态扩展 |
| `.gguf` | llama.cpp | CPU 多线程、会话内 KV 前缀复用（长对话不重复 prefill）|

- **模型管理**：从本地存储选择模型文件，复制到 App 私有目录后可反复选用；「模型/API」页顶部选运行方式（CPU / GPU），下面分「对话模型 / 绘图模型 / 打标（Tagger）」三个子页（左右滑动切换），其中「对话模型」与「绘图模型」页内各自再分「模型 / API」两个子页；各类模型均可查看 / 选择 / 删除
  - 运行方式（CPU / GPU）的作用范围：**只有三条路径带 GPU 代码**——**绘图**（Vulkan）、**打标**（NNAPI）、**对话 `.litertlm`**（LiteRT-LM 的 GPU，底层是 OpenCL / Vulkan）；**对话 GGUF 始终 CPU**（所用绑定未含 GPU 后端）。这三条 GPU 路径**目前都只在构建侧验证过，均未经真机实测**——理论上可用，实际能不能用取决于机型的驱动与显存；设备不支持或初始化失败会自动回退 CPU，绘图页状态行会显示实际使用的后端
- **多对话**：新建 / 切换 / 删除对话，记录持久化在设备本地（`sessions.json`），互不干扰
- **系统提示词**（2.0.x 起）：对话页齿轮按钮打开底部抽屉编辑，**按对话保存**，不是全局一份。保存后对当前对话**立即生效**，历史照常保留，不用重新开一个对话；「清空」的方式是保存一个空输入框
- **思考分离**：思考过程与正文分开显示、可折叠；思考开关对两种格式都生效
- **Markdown 渲染**：标题、粗斜体、删除线、有序/无序列表、行内代码与代码块、引用、分隔线、表格、可点击链接
- **流式体验**：逐 token 输出；自动跟随滚动，手动上翻即暂停，右下角浮出回底按钮；生成中可随时中断、也可继续打字
- **重新生成**：一键重跑，**会带上这一轮原来的图片与文件**（还原到输入框上方的附件条，可直接看到）；用随机种子保证结果不重复
- **图片输入（多模态）**：输入框左侧「＋」向上展开抽屉，可选「拍照 / 图库」，一次最多 4 张；图片直接显示在气泡里，**点击全屏查看（双指缩放 / 拖动 / 双击放大）**，**长按**弹出菜单：保存到相册 / 引用（放进输入栏待发）/ 发送至图生图 / 发送至 Tagger
  - `.litertlm`：需**多模态模型**（如 Gemma 3n）；App 会自动探测模型是否支持视觉输入，不支持时点「＋」直接提示
  - `.gguf`：需**视觉模型 + 配套 `mmproj` 文件**；在「模型/API」页·对话模型里导入并选择 mmproj，**必须选好 mmproj 再加载模型**
- **文件 / 文档输入**：同一个「＋」抽屉里的第三项「文件」，一次最多 2 个
  - **纯文本**：`.txt` / `.md` / `.json` / `.csv` / `.log` / `.xml` / 各类代码等（UTF-8 / GBK 自动识别）
  - **文档**：`.docx` / `.pptx` / `.xlsx` / `.odt` / `.ods` / `.odp` / `.epub` / `.rtf` / `.html` / **`.pdf`** —— 抽出正文（表格按制表符分列、段落分行、幻灯片 / 工作表 / 页数会标注在附件上）后按上下文预算截断
  - `.doc` / `.xls` / `.ppt`（97-2003 老二进制格式）会明确提示「请另存为 .docx / .xlsx / .pptx 或 PDF」
  - 正文**随那一条消息**发给模型，不进历史；气泡上显示文件名与字数（截断会标注）
- **对话参数**：「模型/API」页·对话模型里可调上下文长度、最大输出、温度、Top-K、Top-P、重复惩罚、思考预算、随机种子；**按模型分别保存**，输入即存；上下文长度与最大输出要**重新加载模型**才生效
- **看不见图的对话模型可以「借」打标模型看图**：对话模型本身不支持图片（没有多模态、也没配 mmproj）但已加载打标模型时，模型会自己调用打标模型（输出 `<tag>` 命令 → App 对图片打标 → 标签作为工具结果回传），再据此回答；阈值与标签数由模型自定，BGR/RGB 跟随绘图页 Tagger 的设置；自己能看图的模型不会走这条路
- **API 服务端（把手机当服务器）**：在「模型/API」页 · 对话模型 · 顶部「API」子页里一键开启，把**已加载**的本地模型开放成 **OpenAI 兼容**接口（`POST /v1/chat/completions` 流式/非流式、`GET /v1/models`、`GET /health`）；同一网络的手机 / 电脑 / 任何 OpenAI 客户端都能直接连。支持可选 API key、自定义端口、常驻通知与锁屏不断线（详见下节）。**绘图模型也能单独开放**成图像生成接口，它有一整套自己的设置（端口 / key / 开关），与对话这边互不影响

## 绘图

引擎是 [stable-diffusion.cpp](https://github.com/leejet/stable-diffusion.cpp)，读取 **GGUF 格式**的 Stable Diffusion 模型。

> sd.cpp 源码在 `app/src/main/cpp/sd/`，构建时由 NDK + CMake **现场编译**（不再手工塞预编译 `.so`），
> 所以改了 C++ 直接 `assembleRelease` 即可，不存在「源码改了但包内是旧库」的情况。

- **三种模式**：参数区分「文生图 / 图生图 / Tagger」三个子页
  - **文生图**：填提示词直接生成
  - **图生图**：从相册选一张参考图当底稿，配合提示词与「重绘强度」（0.05~0.99）改风格 / 换背景 / 精修；选图后自动把输出尺寸对齐参考图（64 的倍数）
  - **Tagger**：把图片反推成 Danbooru 风格标签（详见下节）
- **参考图**（2.1.0 新增）：最多两张，模型会连同提示词一起参考它们，而不只是看提示词。**它和图生图不是一回事**——图生图的起始图会变成画布本身（编码 → 按「重绘强度」加噪 → 再去噪），构图因此被固定；参考图则是作为独立 token 追加在画布之后、全程保持在 timestep 0 的干净状态，画布本身从噪声开始，所以**构图完全自由，模型学的是风格**。
  - 卡片只在当前模型接受参考图时才出现。这个能力是**问引擎的**，不按家族名猜——FLUX 只有 Kontext 变体接受参考图，把参考图交给不认识它的模型会改变模型预期的图结构。换到不支持参考图的模型会清空已选
  - 适用于 Krea2 的 `krea2_turbo_style_reference` LoRA、FLUX Kontext、Qwen-Image-Edit、Fibo 2、Longcat、MageFlow
  - ⚠ **参考图不会被缩放**：给多大就按多大算。256×256 画布旁边放一张 1024×1024 参考图，代价是画布的十六倍。请把参考图裁到与画布相近的尺寸
- **参数默认值**：每个参数页都有「设为默认值 / 恢复默认」（点击后需确认）；文生图与图生图**按 LoRA 开/关各存一套默认**，切换 LoRA 开关会自动套用对应那套
- **生成历史**：结果页保留本次运行最近 30 张，可翻看 / 单张删除 / 一键清空；**只存在内存里，关掉 App 即清空**
- **参数**：宽高（64 的倍数）、步数、CFG、种子、采样器、调度器都能调，**重启后自动记住**（提示词不保留）。可选采样器已与 sd.cpp 完全对齐（含 DPM++ 2M SDE / SDE B&T / LMS / Res Multistep 等）
  - **Shift**（2.1.3 新增）：flow-matching 模型的时间步偏移。留空 = 用该模型自带的默认值（Ideogram 4 / FLUX.2 Klein 1.0、Krea 2 1.15、Fibo 2.0 3.0、MOSS-Image 5.0、FLUX.3 Image Klein 6.93），填了才覆盖。只对 flow 系模型有意义——SD1.5 / SDXL / PixArt 这类 EPS 预测的模型会忽略它
  - **采样缓存**（2.2.0 新增）：命中时整步跳过网络计算、直接复用上一步结果，是唯一真能省时间的开关。两个模式按模型结构分工、**互斥**：**EasyCache** 给 DiT（SD3 / Flux / Qwen / Krea2 / MOSS / Fibo / H3），**UCache** 给 UNet（SD1.5 / SD2 / SDXL）。选错了引擎只记一条警告当作没开，不会崩。**缓存阈值**留空 = 该模式的默认值（EasyCache 0.2 / UCache 1.0），调大 = 跳得更多、更快但画面更糊
  - **CLIP skip**（2.2.0 新增）：文本编码器的层截断，1 = 最后一层、2 = 倒数第二层。留空 = 模型默认（SD1 取 1，SD2 / SDXL 取 2）。**只对 SD1.5 / SD2 / SDXL 生效**——T5 和 LLM 编码器没有这个概念，填了也没用
- **深色模式**：「关于」页的「设置」分区里是三档滑块（**亮 / 跟随系统 / 暗**），重启后记住；切换**就地换色**、不重启 App，已加载的模型与会话都保留；页面底、卡片、输入框、按钮、对话框、状态栏与导航栏全部跟随
- **LoRA**：App 内一键下载 LCM-LoRA（HuggingFace 官方 / hf-mirror 双源），可把 20 步压到 4~8 步；也可**导入本地 LoRA**（`.safetensors` 单文件）。
  - **可同时挂多份**（2.1.2 新增）：模型页的列表改成多选，点一下选中/取消，选中的条目会显示自己的权重。文生图与图生图的参数卡里，**每选中一份就多一行对应的权重输入框**，各自独立——两页编辑的是同一份数据，切页会自动同步
  - ⚠ **权重不是简单相加**：两份都设 1.0 通常是互相打架（画风糊、细节脏），一般把各自降到 0.5~0.8。每多挂一份，内存与加载时间都会增加
  - 权重填 0 等于不挂这一份，会在下发引擎前就跳过，不会白加载文件
- **模型导入**：两种方式——**单文件**（一个 `.gguf`；SD1.x/2、SDXL、SD3/3.5、Flux、Qwen-Image 的 all-in-one 版都走这条）与**多文件**（按家族补齐槽位：SD3/3.5、Flux、Qwen-Image、HiDream、PixArt、MOSS-Image、视频等）。多文件时先选类型（家族）与主模型，再在「模型槽位」里逐个补配套文件；每个模型集的文件存在各自子目录里，列表里可点选 / 长按删除
  - **PixArt**（2.1.0 新增）走多文件，三个槽位：扩散模型 + **T5-XXL** + VAE。**它完全不用 CLIP**——`caption_channels` 4096 就是 T5-XXL 的 hidden size。可以直接用 diffusers 导出的原件（`PixArt-alpha/PixArt-Sigma-XL-2-256x256`），不需要事先改名
  - **MOSS-Image**（2.1.0 新增）走多文件，四个槽位：扩散模型 + LLM 编码器 + VAE + **Tokenizer JSON**。最后那个槽是 2.1.0 新加的，只接受 `.json`——MOSS（连同 Lens、PiD）没有内置词表回退，缺了会直接拒绝加载
  - **MiniMax-H3-Image / P-H3-Image**（2.2.0 新增）走多文件，三个必填槽位：扩散模型 + **Qwen3-VL** 编码器 + **Sol-H3 VAE**。两个版本引擎自己认，不用你选：编码器用 Qwen3-VL-**32B** 就够；用 Qwen3-VL-**4B** 时必须再补一份 P-H3-Image 的**文本连接器**（「文本连接器」槽），缺了 sd.cpp 会明确报出来。它**不要求**外部 `tokenizer.json`（有内置词表回退），参考图走 `qwen` 预设，默认 Euler + Discrete、shift 1.0。注意 H3 的**视频**能力不在这一支——这两个版本出的是单张图
  - **SDXL 只支持单文件**：上游 sd.cpp 要在「第二个文本编码器与主模型在同一个文件里」才能认出 SDXL，拆成 unet + CLIP-L/CLIP-G 多个文件的 SDXL 加载会直接失败——请用单文件 SDXL（有 2.5GB 级的量化单文件）
  - 多文件真正适用的是「官方本来就拆开分发」的家族：Flux、SD3.5、Qwen-Image、MOSS-Image 等；这类模型最小组合也在 8GB 以上。**8GB 不等于跑不动**——能不能跑取决于你自己的设备，见[已知限制](#已知限制)
- **GPU 加速（可选，⚠️ 仅构建侧验证、未真机实测）**：在「模型/API」页把运行方式切到 **GPU**，绘图会使用设备的 Vulkan 后端（文生图 / 图生图都生效）；设备没有 Vulkan 或初始化失败会**自动回退 CPU**，实际用的是哪个后端会显示在绘图页状态行
- **TAESD 加速（可选）**：在「绘图模型」页的**「模型槽位」**里给它挂一份 TAESD 权重（填了就用、清除即停）。它用一个很小的自编码器替代 VAE 做编解码，CPU 出图的最后一步快很多，代价是画面细节略有不同
- **推理线程数（全局设置）**：「关于」页 →「设置」里能填 **CPU 线程数**（输入框，显示成「输入 / 上限」；**上限 = 设备真实可用核数**，超出会被自动改到上限、填 0 会变成 1），**管的是所有 CPU 推理**——绘图（stable-diffusion.cpp）、对话 GGUF（llama.cpp）、打标（ONNX Runtime）三条路径共用同一个值，**下次加载模型时生效**。（对话的 `.litertlm` 走 Google LiteRT-LM，该库没有线程数参数，不受此项控制）
- **剩余时间单位（全局设置）**：出图时的进度行会给出「还剩多久」，单位在「关于」页 →「设置」→「剩余时间单位」里选 **秒 / 分钟**，**默认秒**。估算按「首步到现在的平均每步耗时」外推剩余步数；首步之前的文本编码不计入（那段和步数不成比例，算进去会高估）
- **对话页出图**：语言模型与绘图模型都加载时，直接说「画一张…」就会调用绘图模型生成
- **绘图接口（可选）**：把已加载的绘图模型开放成 OpenAI 兼容的 `/v1/images/generations`，供局域网内的客户端出图；默认不开放，开关在「模型/API」页 · 绘图模型 · 「API」子页（详见「API 服务端」一节）
- 顶部「参数 / 结果」两个视图可左右滑动切换；结果页可把图片保存到相册

## 视频生成

同一套引擎的另一条管道：sd.cpp 的 `generate_video()`。模型仍从「绘图 → 模型 → 导入」进来（类型选「视频（Wan / LTX-V 等）」，槽位 diffusion + vae 必填，t5xxl / clip_vision / audio_vae 按模型补），但**出片不在绘图页**——在 **Ponko-EX → JSON 插件 → 视频生成**。

- 先选模型集并**加载**（视频模型十几 GB，加载要几分钟），之后换提示词不用重新加载
- 参数：提示词 / 反向提示词 / 帧数 / 帧率 / 宽高 / 步数 / 文本引导 / 采样器 / 调度器 / 种子
- 每帧写成一张 PNG 到应用私有目录 `draw/videos/<时间戳>/`；结果页按你设的帧率轮播，带拖动条；采样过程中另有一张逐步更新的实时预览
- 进度两段式：加载百分比 → 「第 N/M 步 · 已 X 秒 · 剩余约 Y 秒」；「停止」在下一个采样步之前退出

**这一版的边界**（写清楚，免得按错误的预期下 20 GB）：只有**文生视频**（还不能喂首帧 / 尾帧 / 参考视频）；产物是 **PNG 序列不是 mp4**（App 内没有编码器）；不保留音轨；同时只跑一个任务；离开页面就会释放模型 context（十几 GB 映射，和绘图模型同时活着在 8 GB 机器上会直接崩）。能跑哪些模型取决于 sd.cpp（2026-11-13 快照）认不认——HunyuanVideo 1.0 / Wan 2.x / LTX-V / MiniMax-H3 在列，**HunyuanVideo 1.5 的架构和加载器找的对不上，没验证过**。

## JSON 插件

和 Ponko-EX（独立 APK + AIDL）并列的另一种插件：**一个 `.json` 文件**，描述页面怎么排、每个按钮调哪个宿主动作。没有代码、没有进程、不用签名。放在 `filesDir/json-plugins/`，插件页的「导入 JSON」可以从系统文件选择器选一份。

- 上面那个视频页本身就是一份 JSON 插件，随包带着、首次启动解包，可以当模板改
- 控件：文本 / 分组 / 开关 / 滑块 / 单选 / 单行与多行输入 / 按钮 / 进度条 / 状态行 / 日志框 / 图片 / 标签页 / 行与分组 / 分隔线，外加宿主提供的**模型集选择**与**帧播放器**
- 动作：`host.video`、`host.cancel`、`host.video.load`、`host.video.unload`；对 Ponko-EX 插件还有 `plugin.set` / `plugin.invoke` / `plugin.engine` / `plugin.synthesize`
- 唯一的变量是 `$ui.<key>`；**一条动作 = 一个调用**，文件不描述数据流，宿主也不回写文件（控件值按插件 id 存在偏好里）
- 认不出的控件类型 / 宿主没有的动作会直接显示在页面上，不静默失败

## API 服务端（把手机当服务器）

把手机上**已经加载**的对话模型开放成 OpenAI 兼容接口，其它设备用现成的客户端就能调用——手机上跑推理，客户端只当界面。

> **对话与绘图是两套独立的东西**，各有各的端口、key、开关和统计（默认 8080 / 8081），
> 可以只开一个、也可以两个都开。区别在于服务对象、资源占用与安全暴露面完全不同——
> 出图一张要几十秒且吃满 CPU、通常只该在可信网络里开，而对话接口是给人天天连的。
> 两者**共用一个前台服务与一条常驻通知**（Android 的前台服务只是「保住进程」的机制，起两个只会多出一条通知）。

- **怎么开**：「模型/API」页 → 对话模型 → 上方「模型 / API」子页签切到 **API** → 点「启动服务」。**启动服务本身不要求先加载模型**：服务只是把 HTTP 端口架起来，没加载对话模型时对话接口返回 503（只影响那一个接口），加载之后立刻可用
- **接口**
  | 方法 | 路径 | 说明 |
  |---|---|---|
  | POST | `/v1/chat/completions` | 对话；`"stream": true` 走 SSE 流式（标准 `data: {...}` + `data: [DONE]`） |
  | GET | `/v1/models` | 当前模型（OpenAI 格式） |
  | GET | `/health` | 存活探测：模型名 / 是否就绪 / 是否忙 |
- **客户端怎么填**：Base URL = `http://<手机在局域网里的 IP>:8080/v1`（App 里会直接显示地址，点一下即复制），API Key 填你设置的（没设就随便填，客户端一般要求非空）
- **端口 / key**：端口默认 **8080**（可改，改完自动重启该服务生效）；API key **可选**——不设就是不校验
- **运行方式**：前台服务（`specialUse` 类型，避开 Android 15+ 对 dataSync 的 6 小时限制）+ 常驻通知 + WifiLock，App 退到后台、锁屏都继续服务；通知里可直接「停止」
- **一次一个请求**：本地模型跑不了并发，忙时返回 429（标准限流语义），客户端重试即可
- **上下文续跑**：客户端每轮会重发整段历史；服务端能识别「同一段历史 + 新问题」并复用已有会话（gguf 走 llama.cpp 的 KV 复用），不会每轮从头算
- **安全提示**：服务监听本机**所有**网络接口（含公网地址）。不设 key 时，任何能连到该地址的人都能调用你的模型和电量——**是否对公网开放请自行评估**（建议设 key，或只在可信网络里用）

### 绘图接口（`/v1/images/generations`）

把**已经加载**的绘图模型开放成一个 OpenAI 兼容的文生图接口，客户端传一句 prompt 就能让手机出图。
**它是独立的一套**：自己的端口（默认 **8081**）、自己的 key、自己的开关，与对话 API 互不影响。

- **怎么开**：「模型/API」页 → 绘图模型 → 上方「模型 / API」子页签切到 **API** → 点「启动服务」。不用跑到对话模型页去
- **默认关闭**：出图一张要几十秒到几分钟且吃满 CPU，不希望被同一个网络里的设备随便触发
- **客户端怎么填**：Base URL = `http://<手机IP>:8081/v1`（**注意端口与对话那边不同**，App 里两处都会各自显示地址、点一下即复制）
- **请求**：`{"prompt": "..."}` 最简即可。可选 `n`（1~4）、`size`（如 `"512x512"`）、`seed`、`steps`、`cfg_scale`、`negative_prompt`；**没传的参数沿用绘图页当前设置**（步数 / CFG / 尺寸 / 采样器 / 调度器 / LoRA），结果里的尺寸与 LoRA 也是这一套
- **返回**：`{"created": …, "data": [{"b64_json": "…"}]}`——只支持 `response_format=b64_json`，本机没有公网 URL 可以当图床，所以给不了 `url` 形式
- **自定义采样调度（`sigmas`）**：请求里多给一个 `sigmas: [浮点数组]`，就**完全跳过调度器计算**，按你给的表采样；此时步数以表长为准（`表长 - 1`），`steps` 被忽略。配套的 `POST /v1/sigmas` 返回当前参数下 sd.cpp 会用的那张表（`{"sigmas":[…],"steps":N}`，可带 `steps` / `scheduler` / `width` / `height`），拿到后自己裁一段再传回来即可——「少走最后一段 sigma」这类变体就是这么做的，宿主本身不认识任何采样器名字

## 打标（Tagger）

- **本机离线**的图像反推标签：导入 Danbooru 系 ONNX 打标模型（`.onnx`，如 WD14）+ 配套标签表（`selected_tags.csv`），不内置、不下载
- 参数区「Tagger」页：选图 → 设阈值（默认 0.35）/ 最多标签数（默认 40）/ **通道顺序**（默认 BGR）→ 输出标签
  - 「通道顺序」是给不同预处理模型留的开关：WD 系官方预处理是 BGR；少数重导出模型把 BGR 烘进了权重，这时切到 RGB 才对（颜色 / 发色识别错时可切换试试）
- 标签可一键**发送至文生图 / 图生图**（发送前弹确认框）；结果页也可把生成的图**发送至图生图**或**发送至 Tagger**
- 多份打标模型 / 标签表可在「模型/API」页列表里点选切换；「加载 / 卸载打标模型」按需加载，用完可卸载释放内存
- 加载后的打标模型还可以被**看不见图的对话模型当工具调用**（模型输出 `<tag>` 命令 → App 打标 → 标签回传 → 模型据此作答），详见「对话」一节
- 后端跟随「模型/API」页的运行方式：CPU，或选 GPU 时走 NNAPI

## 插件（Ponko-EX）

Ponko 的核心是「本地推理 + 宿主界面」。**具体能力（语音合成、语音识别、图像生成……）可以由插件提供**，
不必等都塞进主 APK —— 这样不同人的需求能各自长，主程序保持轻。

- 插件是**独立的 APK**，装好后在底部第四个标签 **Ponko-EX** 里「启用」→「进入」就能用
- 插件有**自己的进程**：它崩了不会拖死 Ponko，但推理期间请别强杀它
- 官方示例与开发仓库：[**visitor257/Ponko-EX**](https://github.com/visitor257/Ponko-EX)

> **这里只是其中之一，不是唯一来源。** 插件协议是公开的，任何人都可以写；
> 装了别人开发的插件同样能用，只要它符合协议并且签名一致（见下）。
> Ponko-EX 是**开发和文档**仓库（插件开发手册中英双语 + 官方示例），
> 也可以直接拿来当自己插件的起点。

### 关键限制：必须同签名

**插件与 Ponko 必须用同一把密钥签名**，否则系统会拒绝连接（`SecurityException`）。
这是 Android 的签名级权限机制，不是 Ponko 加的锁 —— 好处是**别的 App 无法冒充插件**去读你的模型和输入。

所以从别处拿到第三方插件时，通常需要**自己重新签名**才能装。签名不同时，
Ponko-EX 页面上会直接说明原因（「签名不一致：Ponko=…，插件=…」），不会让你瞎猜。

### 自己写一个

见 [Ponko-EX 的插件开发手册](https://github.com/visitor257/Ponko-EX/blob/main/doc/plugin-guide.md)：
能力声明、界面 schema（宿主渲染，插件只给数据）、AIDL 协议、多语言、发版检查清单。
宿主与 SDK 的版本兼容是**双向**的（插件比宿主新 / 旧都会提示，但都仍然可用）。

## 诊断日志

出问题时**不需要 adb、不需要 root**：模型页点「诊断日志」，弹窗里是完整报告，
一个「复制报告」按钮，粘进 issue 就行。

报告里包含：版本、机型、Android 版本、ABI、内存（见下）、磁盘余量、
**已导入的每个绘图模型文件及其大小**，以及各模块日志的尾部。

### 四个模块各一份日志

不是一份大文件。**各模块的隐私敏感度差很远**，混在一起只能取最严的标准，
结果是要复现的那类问题反而记不下来。

| 模块 | 文件 | 记什么 | prompt |
|---|---|---|---|
| 绘图 | `logs/draw.log` | 加载阶段、槽位名+大小、生成参数、**每一步**、耗时 | 前 80 字 + 总长 |
| 对话 | `logs/chat.log` | 后端、条数、字符数、角色分布、耗时 | **只记长度，不记内容** |
| 打标 | `logs/tagger.log` | onnx/csv 名与大小、标签数、输入尺寸、耗时 | — |
| 插件 | `logs/plugin.log` | 每次绑定尝试、失败原因（含两边签名指纹） | — |

对话只记长度是刻意的：你在那里说的话是你自己的东西，而排查"为什么慢/为什么崩"
并不需要原文。

### 崩了也能查

每一行**写完就落盘**，因为要抓的多是 native 崩溃（C++ abort、被系统 low-memory-killer
杀掉）—— 那类崩溃走不到 Java 的异常捕获，进程直接消失，缓冲区里没写出去的一律丢失。

另外有两个**信号文件**，它们存在就说明上次没走到正常收尾：

| 文件 | 含义 |
|---|---|
| `draw/.loadstage` | 崩在**加载模型**阶段 |
| `draw/.genstage` | 崩在**出图**阶段 |

下次启动时模型页会据此给出提示，两者的话术和应对方式不同：
加载崩多为"模型打不开"，出图崩多为"权重总量放不下内存"（换更小的量化 / 换小模型 / 降分辨率）。

> 为什么要分开：大模型（Flux、SD3.5-Large）在 mmap 下**加载是成功的**（mmap 惰性，
> 只读元数据），到第一次出图才把权重真正读进内存、然后爆掉。
> 只看加载日志会得出"加载正常"的错误结论。

### 关于"可用内存"

报告里 `availMem` 和 `java heap max` 是两行分开的数字，别混：

- **`availMem`** = 系统当前还能给这个进程的内存，**模型权重受它约束**
- **`java heap max`** = Dalvik/ART 堆上限，只有几百 MB，**和模型能不能装下无关**

"我手机 16GB 怎么会不够"通常是拿整机内存比对了权重总量 —— 系统本身要吃掉相当一部分，
而大模型的权重又是 GB 级别。报告把三档数字（avail / total / heap）并列，差距一看就明白。

### 日志不翻译

日志内容**固定英文，不随系统语言变化**；界面文案才是中英双语。

理由是日志要当证据用：中文设备写「设备：…」、英文设备写「device: …」的话，
两个人报的同一故障会互相 grep 不到。

## 权限

拍照、选图、保存到相册都**不需要**申请存储读取权限；除下表列出的以外，App 不再声明其它权限。

| 用途 | 是否需要权限 | 说明 |
| --- | --- | --- |
| 拍照 | **不需要 `CAMERA`** | 通过 `ACTION_IMAGE_CAPTURE` 交给系统相机 App 去拍，拍照由相机应用完成，App 只接收结果。若声明了 `CAMERA` 却未获授权，反而会抛 `SecurityException`，所以是故意不声明的 |
| 选图（图库 / 文件） | **不需要存储读取权限** | 走系统文件选择器 `ACTION_GET_CONTENT`，只对你**亲自点中的那一个文件**拿到临时读取授权（`content://`），不是整个存储；因此也不需要 `READ_MEDIA_IMAGES` / `READ_EXTERNAL_STORAGE` |
| 保存图片到相册 | **Android 10+ 不需要** | 通过 `MediaStore` 写入自己创建的媒体文件，属系统允许的免权限操作 |
| 保存图片 / 拍照 | **Android 9 及以下需要** | 这两项需要 `WRITE_EXTERNAL_STORAGE`（manifest 里以 `maxSdkVersion="28"` 声明，仅在 9 及以下生效），且**只在 Android 9 上首次保存/拍照时才弹窗申请**；Android 10 及以上永远不会请求它 |
| 下载 LoRA | `INTERNET`、`ACCESS_NETWORK_STATE` | 只用于「LoRA 加速」里手动下载 LCM-LoRA（HuggingFace / hf-mirror）。**不下载就不联网**，其余功能无需联网 |
| 模型 / 会话 / 图片存储 | **不需要权限** | 全部存在 App 私有目录（`filesDir/`），属应用沙箱 |
| **API 服务端**（可选功能，默认关闭） | `FOREGROUND_SERVICE`、`FOREGROUND_SERVICE_SPECIAL_USE`、`POST_NOTIFICATIONS`、`WAKE_LOCK`、`ACCESS_WIFI_STATE`、`CHANGE_WIFI_STATE` | 只在开启「API 服务端」时用到：常驻前台服务（`specialUse`）+ 常驻通知 + WifiLock（灭屏不断线）；**不开这个功能就完全用不到**；拒绝通知授权也不影响服务本身，只是看不到常驻通知 |

- 相机、图库返回的 `content://` 授权是**临时的**，所以导入时会立刻复制一份到私有目录（这也是「选完模型要复制」的原因）
- `<queries>` 里的 `IMAGE_CAPTURE` 是 Android 11+ 的**包可见性**声明，不是权限
- 不申请位置、通讯录、麦克风等权限；**通知（`POST_NOTIFICATIONS`）与前台服务相关权限只在开启「API 服务端」时才会用到**

## 多语言

界面文案全部资源化（`res/values` = 英文，`res/values-zh` = 中文），**跟随系统语言**自动切换，无需设置项。
**插件页也一致**（含插件提供的文案）；宿主还会把当前界面语言通过 `hostLocaleTag` 告诉插件，
所以插件可以自行决定怎么用 —— 但它遵循 Android 自己的资源回落规则就已经够了。

**日志是例外：固定英文，不进资源。** 它是证据不是界面 —— 见[诊断日志](#诊断日志)。

底部第五个标签是「关于」页，里面分两个可折叠分区：**「设置」**（主题三档滑块：亮 / 跟随系统 / 暗）与 **「关于」**（版本号与安装时间、应用简介、思考模式说明、许可与第三方组件清单、作者与项目地址）。

## 构建

需要 JDK 17 + Android SDK（compileSdk 36）+ **NDK 27.3** + **CMake 3.31.6**。

```bash
gradle assembleRelease
# 产物：app/build/outputs/apk/release/app-release-unsigned.apk（未签名）
```

签名与交付脚本见 `tools/`：

```powershell
# 用 keystore 签名（v1 + v2 + v3 全方案）
# 口令不在脚本里：读项目根 keystore.properties（已 gitignore），或环境变量 PONKO_KS_PASS
powershell -ExecutionPolicy Bypass -File tools/sign-apk.ps1 -Apk app\build\outputs\apk\release\app-release-unsigned.apk
# 一键：构建 + 签名 + 拷共享盘 + 上传网盘
powershell -File tools/build-release.ps1
```

- `minSdk 28` / `targetSdk 36`，**仅 arm64-v8a**（原生库限制，需真机，模拟器跑不了）
- C++ 首次全量编译 sd.cpp + ggml 是最慢的一次（取决于 CPU 核数）；C++ 未改动时增量编译很快
- 主要依赖：`com.google.ai.edge.litertlm:litertlm-android:0.17.0`、`net.ladenthin:llama-android:5.1.0`、`com.microsoft.onnxruntime:onnxruntime-android:1.22.0`、`com.tom-roush:pdfbox-android:2.0.27.0`、`io.noties.markwon:*:4.6.2`
- CMake 现场产出：`libstable-diffusion.so`（sd.cpp 本体）、`libponko_sd.so`（JNI 桥）
- Vulkan 后端（可选 GPU 绘图）不需要安装 Vulkan SDK：`glslc` 与 SPIRV 头文件都用 NDK 自带的；交叉编译时还需要一个**宿主编译器**来构建着色器生成工具（Windows 上是 MSVC，`tools/build-release.ps1` 会自动载入 `vcvars64` 环境）

## 模型从哪来

- `.litertlm`：HuggingFace 上的 `litert-community` / `google` 组织（Gemma 系列等）
- `.gguf`（对话）：HuggingFace 上任意 GGUF 量化模型；手机 CPU 上建议 **1B~3B、Q4 量化**
- `.gguf`（绘图）：stable-diffusion.cpp 格式的 SD1.5 系模型（如 Anything V5）
- **TAESD**（可选）：`madebyollin/taesd` 的 `diffusion_pytorch_model.safetensors`（约 10 MB）。**编码器与解码器都必须在**——只有解码器的文件（如 ComfyUI 的 `taesd_decoder.pth`）会被直接拒绝，因为图生图要用编码器
- **PixArt**（Sigma / Alpha，多文件）：`PixArt-alpha/PixArt-Sigma-XL-2-256x256` 里的 `transformer/` 作为扩散模型、`t5-v1_1-xxl-encoder-Q3_K_S.gguf` 作文本编码器、再配一份 VAE。**Sigma 用 SDXL 的 VAE**（缩放因子 0.13025）；Alpha-512 用 SD1.5 的（0.18215）。⚠ 这两个 VAE 文件是 319.1 MB 和 319.2 MB，光看大小分不出来，选错了会偏色
- **MOSS-Image**（多文件）：`Comfy-Org/MOSS-Image` 下的 `diffusion_models/moss_image_sft_int8_convrot.safetensors`、`vae/flux2-vae_small.safetensors`、`text_encoders/qwen3.5_9b_*`，外加 **Qwen3.5 的 `tokenizer.json`**（不是 Qwen3-VL 那份）。LLM 编码器可以用 2-bit 的 GGUF（`unsloth/Qwen3.5-9B-GGUF` 里的 `UD-IQ2_XXS`，约 3 GB），比 7 GB 的 w4a8 省一半多内存。最小完整组合约 **12 GB**
- **LoRA**：`lcm-lora-sdv1-5.safetensors`（约 130 MB），App 内可直接下载；本地 `.safetensors` 也可直接导入
- **打标模型**：Danbooru 系 tagger 的 `.onnx` + 配套标签表 CSV（两者必须成对；如 WD14 的 `wd-v1-4-swinv2-tagger-v2` 与 `selected_tags.csv`）

## 已知限制

- 对话上下文默认 4096 tokens（可在「模型/API」页调整；LiteRT-LM 侧不能超过模型自带的上限），超出后依赖 llama.cpp 的 context shift 滑动窗口
- 对话用的 GGUF 目前仅走 CPU（所用绑定未包含 GPU 后端）
- 「关闭思考」依赖模型自带的对话模板，个别模型可能仍会输出思考内容
- 绘图默认是纯 CPU 推理，512×512 比 256×256 明显更慢；把运行方式切到 GPU 可尝试 Vulkan 加速，设备不支持会自动回退 CPU（实际后端显示在绘图页状态行）。**不同架构的单步成本差别很大**：参数量、是否 flow 预测、文本编码器的规模都会影响，别拿一个模型的速度去推另一个
- **GPU 支持目前只是「理论上可用」，未经真机验证**：只有绘图（Vulkan）、打标（NNAPI）、对话 `.litertlm` 这三条路径带 GPU 代码，三者都只在构建侧验证过，**未在任何手机上实测**；机型驱动不稳 / 显存不足时自动回退 CPU（绘图页状态行会显示实际后端）；对话 GGUF 没有任何 GPU 后端，只能 CPU
- 绘图量化等级写死在模型文件里，App 只读取并显示，不会转换
- **大模型能不能跑，取决于设备，不取决于模型大小**。权重总量比可用内存大，并不预示崩溃：mmap 是惰性加载、分段计算也是开着的，峰值远低于权重总和。**唯一的可靠判据是在你自己的机器上真跑一次**，别根据别人手机上的表现下结论
- **⚠ 跑多久取决于你的设备，不要照搬别人的数字**。同一个模型在不同 SoC、内存带宽、散热和线程数下，单步成本能差好几倍。嫌慢就降分辨率、减步数、换更小的量化
- **真正会崩的是「权重加激活确实塞不下」**：常见表现是**加载成功、出图时闪退**（加载成功是因为 mmap 惰性，权重还没真正读进内存）。这类崩溃会记进[诊断日志](#诊断日志)，报告里把模型大小和 `availMem` 并排给出，差多少一目了然
- **尚未验证的**：PixArt **Alpha**（512 变体）没测过，只验证了 Sigma；MOSS 在官方推荐的 CFG 下也没跑过，负向提示词这条路完全没走过；**MiniMax-H3-Image / P-H3-Image（2.2.0）** 已在 15.6 GB 内存的真机上跑通（Qwen3-VL-**4B** 编码器 + Sol-H3 VAE，全套 13.4 GB），512×512、6 步能出一张干净的图，但**每张约 25 分钟**——权重塞不进内存，扩散阶段一直在读盘，慢而不坏；32B 编码器那一档没试过，普通手机也塞不下
- **采样缓存与 CLIP skip**（2.2.0）只做了静态核对和构建，**没在真机上比对过出图质量**——先用默认阈值试一张，画面糊得明显就把阈值调小
- 绘图原生库用 `-march=armv8.2-a+dotprod+fp16` 编译，需要 2019 年后的 64 位 ARM 设备
- 打标支持 Danbooru 系的 ONNX 打标模型（WD14 及其衍生版本等；标签表需为 `tag_id,name,category,count` 格式）；`.onnx` 与标签表 CSV 必须配套导入
- 打标结果离谱（例如发色 / 颜色认错）时先试切换「通道顺序」（BGR / RGB）：BGR 是 WD 系官方预处理，个别重导出模型已把 BGR 烘进权重、需要切 RGB；阈值与标签数也会明显影响结果
- 打标首次运行时才加载模型（常驻数百 MB 内存），可在「模型/API」页手动卸载
- 保存到相册 / 拍照在 **Android 9** 上需要存储权限（首次操作会弹窗）；拒绝授权则该操作失败（Android 10+ 不受影响）
- 图片输入的张数上限为 4 张、文件上限 2 个；`.gguf` 视觉模型必须搭配对应的 `mmproj`，且需在加载模型前选好
- 文件输入支持纯文本与常见文档（`.docx` / `.pptx` / `.xlsx` / `.odt` / `.ods` / `.odp` / `.epub` / `.rtf` / `.html` / `.pdf`）；`.doc` / `.xls` / `.ppt` 老二进制格式需先另存；扫描版 PDF（图片型）抽不出文字；二进制文件直接拒收；单个文件大小上限（纯文本 4 MB、文档 48 MB）；正文按上下文预算截断（默认约为上下文的 1/4）
- TAESD 是可选加速，**不是无损**：它替代 VAE 做编解码，输出与标准 VAE 会有差异；只认 `.safetensors` / `.gguf`
- CPU 线程数是**全局设置**，改动**下次加载模型才生效**（绘图 / 对话 GGUF / 打标三条路径都是加载时把线程数交给 native）；对话 `.litertlm` 不受此项控制（LiteRT-LM 无此参数）
- API 服务端：**对话与绘图两套完全独立**（各自端口 / key / 开关，默认 8080 与 8081），共用一个前台服务与一条通知；**启动服务本身不要求先加载模型**（未加载时对应接口返回 503）；接口只服务已加载的模型；同时只服务一个请求；端口 / key 改动会自动重启对应服务；**不设 key 时完全不校验**，公网暴露风险自负
- 绘图接口只做**文生图**，没有图生图接口；只支持 `response_format=b64_json`；请求一旦开始无法中途取消（会跑完当前这张，客户端断开也一样）；界面正在出图时接口返回 429、API 出图时界面会提示等待（同一个绘图引擎，不能并发）
- 上下文放不下时会自动裁剪更早的对话与文件正文；仍然放不下会给出提示：开个新会话、换短一点的文件、少带几轮旧对话

## 许可

- **代码**：[MIT](LICENSE)
- **美术资源**（应用图标、角色立绘、原始画稿）：版权归作者所有，保留所有权利，**不在 MIT 许可范围内** —— 详见 [NOTICE](NOTICE)

  简言之：可以运行、可以自己构建自己用、可以在 fork 里保留（发布的是源码），
  非商业介绍/评测/引用可贴未经修改的图并注明出处；**不可以**把含这些素材的安装包
  分发出去或上架商店，也不可以修改、二创、单独摘出来再分发。
- **第三方组件**：按各自许可证分发，完整清单见 [NOTICE](NOTICE)

## 第三方组件

| 组件 | 许可证 | 分发方式 |
| --- | --- | --- |
| [stable-diffusion.cpp](https://github.com/leejet/stable-diffusion.cpp) | MIT | 源码随仓库分发（`app/src/main/cpp/sd/`） |
| [ggml](https://github.com/ggerganov/ggml)（另含 Intel / Codeplay / Arm / Mozilla 的贡献文件） | MIT / Apache-2.0 | 源码随仓库分发（`app/src/main/cpp/sd/ggml/`） |
| [Vulkan-Hpp](https://github.com/KhronosGroup/Vulkan-Hpp) / [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) | Apache-2.0 OR MIT | 源码随仓库分发（`app/src/main/cpp/thirdparty/include/`，Vulkan 后端编译需要） |
| sd.cpp 附带第三方文件（stb / json.hpp / httplib / miniz / zip / darts_clone） | Public Domain / MIT / BSD-3-Clause | 源码随仓库分发（`app/src/main/cpp/sd/thirdparty/`） |
| [LiteRT-LM](https://github.com/google-ai-edge/LiteRT-LM) | Apache-2.0 | Gradle 依赖 |
| [llama.cpp](https://github.com/ggerganov/llama.cpp)（经 java-llama.cpp 绑定） | MIT | Gradle 依赖 |
| [Markwon](https://github.com/noties/Markwon) | Apache-2.0 | Gradle 依赖 |
| [PDFBox-Android](https://github.com/TomRoush/PdfBox-Android) | Apache-2.0 | Gradle 依赖（PDF 文本抽取） |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) | MIT | Gradle 依赖（打标 Tagger） |
| Kotlin / kotlin-reflect / kotlinx.coroutines / AndroidX | Apache-2.0 | Gradle 依赖 |
| [commonmark-java](https://github.com/commonmark/commonmark-java)（Markwon 引入） | BSD-2-Clause | Gradle 传递依赖 |
| [Jackson](https://github.com/FasterXML/jackson)（llama.cpp 绑定引入） | Apache-2.0 | Gradle 传递依赖 |
| [Gson](https://github.com/google/gson)（LiteRT-LM 引入） | Apache-2.0 | Gradle 传递依赖 |
| [SLF4J API](https://www.slf4j.org/)（llama.cpp 绑定引入） | MIT | Gradle 传递依赖 |
| FastDoubleParser / Schubfach（Jackson 打包内） | MIT / Boost-1.0 | 随 Jackson 打包（`META-INF/*-LICENSE`） |
| 注解类库（jspecify / checker-qual / error_prone_annotations / JetBrains annotations） | Apache-2.0 / MIT | Gradle 传递依赖（仅注解，无运行时代码） |
| 静态链入 LiteRT-LM 原生库（LiteRT / TFLite、XNNPACK、sentencepiece、HF tokenizers、re2、Abseil、cpuinfo、protobuf、flatbuffers、zlib） | Apache-2.0 / BSD-3-Clause / BSD-2-Clause / zlib | 编入 `liblitertlm_jni.so` |
| 静态链入 ONNX Runtime 原生库（XNNPACK、protobuf、ONNX、Abseil、flatbuffers、re2、cpuinfo 等） | Apache-2.0 / BSD-3-Clause / BSD-2-Clause | 编入 `libonnxruntime.so` |
| LLVM libc++ / libomp（来自 Android NDK） | Apache-2.0 with LLVM Exceptions | `app/src/main/jniLibs/` |

> stable-diffusion.cpp 源码为随仓库分发的副本，为减小体积剔除了本项目用不到的分词器词表（仅保留 CLIP）。
> 本项目**不含任何模型权重文件**；绘图模型（SD1.5 GGUF）、对话模型（`.litertlm` / `.gguf`）、LoRA 以及打标模型（`.onnx` + `selected_tags.csv`）均由使用者自行获取。
> ONNX Runtime 自身还打包了若干第三方组件，其声明见 [licenses/onnxruntime-ThirdPartyNotices.txt](licenses/onnxruntime-ThirdPartyNotices.txt)。
> commonmark / Jackson / Gson / SLF4J 等为**传递依赖**，由所选的 Markwon、llama.cpp 绑定、LiteRT-LM 自动引入。
> 第三方原生库里静态链入的组件（XNNPACK、protobuf、re2、cpuinfo、zlib 等）与各类许可证全文见 [licenses/](licenses/) 与 [NOTICE](NOTICE)。

## 致谢

- [LiteRT-LM](https://github.com/google-ai-edge/LiteRT-LM)（Google）
- [java-llama.cpp](https://github.com/kherud/java-llama.cpp) / llama.cpp
- [stable-diffusion.cpp](https://github.com/leejet/stable-diffusion.cpp)
- [ggml](https://github.com/ggerganov/ggml)
- [ONNX Runtime](https://github.com/microsoft/onnxruntime)（Microsoft）
- [Markwon](https://github.com/noties/Markwon)
- [commonmark-java](https://github.com/commonmark/commonmark-java)
