# camv3.5_hardenc

一个基于 Linux V4L2、Rockchip VENC、TCP 和 epoll 的实时视频采集与分发项目。

这个目录是在 `camv3.5` 软编码版本基础上复制出的硬编码对照版本，目标是以最小改动把 `x264` 软件编码替换为 Luckfox Aura / RV1126B 平台自带的 Rockchip H.264 硬件编码器。

## 项目亮点

- 使用 `V4L2 + mmap` 完成 Linux 摄像头采集，保持现有采集链路不变
- 保留 `NV12` 原始帧格式，直接对接 Rockchip `VENC`
- 使用 Rockchip `RK_MPI_VENC` 实现 H.264 硬件编码，降低 CPU 压力
- 通过“双线程 + RingBuffer”解耦采集与编码发送，缓解处理链路阻塞
- 自定义 `4 字节长度前缀 + 帧数据` 协议，解决 TCP 粘包、半包和帧边界恢复问题
- 网关基于 `epoll` 实现事件驱动接入，支持多客户端拉流
- 通过独立发送队列、关键帧缓存和慢客户端清理，提升播放稳定性

## 技术栈

- C++
- Linux / Ubuntu
- V4L2
- mmap
- Rockchip VENC / Rockit / MPP
- TCP Socket
- epoll
- VLC

## 系统架构

```mermaid
flowchart LR
    A["ISP 输出节点 /dev/video13"] --> B["V4L2 采集 NV12"]
    B --> C["RingBuffer 解耦"]
    C --> D["Rockchip VENC 编码 H.264"]
    D --> F["TCP 发送<br/>4字节长度 + 帧数据"]
    F --> G["epoll 网关"]
    G --> H["HTTP / video/h264"]
    H --> I["VLC 播放"]
```

## 核心设计

### 1. 采集层：V4L2 + mmap

采集端通过 `/dev/video13` 获取摄像头数据，使用以下 V4L2 能力建立采集链路：

- `VIDIOC_QUERYCAP` 查询设备能力
- `VIDIOC_S_FMT` 设置输出格式为 `NV12 1920x1080`
- `VIDIOC_REQBUFS` 申请缓冲区
- `mmap` 将内核缓冲区映射到用户态
- `VIDIOC_QBUF / VIDIOC_DQBUF` 循环取帧
- `VIDIOC_STREAMON` 启动采集

这样设计的原因是 `mmap` 比直接 `read()` 更高效，更适合实时视频场景。

### 2. 编码层：Rockchip VENC 硬编码

这一版刻意保留了原项目的采集线程、缓冲结构和网关协议，只替换编码器内部实现：

- `H264Encoder` 对外接口不变
- 内部改为调用 `RK_MPI_SYS_Init / RK_MPI_VENC_CreateChn / RK_MPI_VENC_SendFrame / RK_MPI_VENC_GetStream`
- 直接把 `NV12` 帧包装成 `MB_BLK` 后送入 Rockchip 硬件编码器
- 输出仍然是 Annex-B 风格的裸 H.264 码流，后续 TCP 传输和网关逻辑无需改动

这样做的好处是可以把“软编码 vs 硬编码”的差异尽量收敛到编码层，方便后续做 CPU、延迟和丢帧表现对比。

### 3. 解耦层：双线程 + RingBuffer

采集端采用生产者-消费者模型：

- 采集线程负责持续抓帧
- 编码发送线程负责从缓冲区取帧、硬编码并发送

为了避免网络发送变慢时拖垮采集链路，项目引入 `RingBuffer`。  
当缓冲区满时，直接覆盖最旧帧，优先保证“画面实时”而不是“每帧必达”。

### 4. 传输层：TCP 帧协议

TCP 是字节流，没有天然帧边界，因此项目自定义了简单协议：

```text
+----------------------+----------------------+
| 4 字节长度（网络序）  | H.264 帧数据         |
+----------------------+----------------------+
```

发送端会先发送帧长度，再发送完整帧数据；接收端按长度前缀持续拼包，直到恢复出一整帧后再处理。

这个设计解决了：

- 粘包
- 半包
- 一次 `read()` 读到多帧或半帧的问题

### 5. 网关层：epoll 分发

网关监听 `8080` 端口，负责同时处理两类连接：

- 摄像头采集端：上传长度前缀帧流
- VLC 客户端：通过 HTTP 拉流

网关的关键处理逻辑包括：

- 使用 `epoll` 统一管理 socket 事件
- 首包探测连接身份
- 重组完整 H.264 帧
- 缓存最近关键帧，帮助新客户端快速起播
- 为每个客户端维护独立发送队列
- 遇到慢客户端时直接清理，避免破坏码流完整性

## 目录结构

```text
camv3.5_hardenc/
├─ camera/
│  ├─ include/
│  ├─ src/
│  ├─ build-aura-sdk/              
│  └─ CMakeLists.txt
├─ camera_gateway/
│  ├─ include/
│  ├─ src/
│  ├─ build-aura-sdk/              
│  └─ CMakeLists.txt
├─ dist-aura-sdk/
└─ README.md
```

## 运行环境

- Ubuntu 20.04 / 22.04
- CMake 3.10+
- g++（支持 C++14）
- Luckfox Aura SDK
- SDK 自带 `aarch64-rockchip1240-linux-gnu` 工具链
- Rockchip `media_out` 头文件和库
- VLC
- 可识别为 `/dev/video13` 的板载 ISP 输出节点

如果运行在 VMware 中，需要确保宿主机已经把 SDK 环境和交叉编译环境准备好。

## 依赖安装

```bash
sudo apt update
sudo apt install -y build-essential cmake vlc
```

## 构建方式

项目采用分别构建的方式。由于 `librockit.so` 依赖 SDK 对应版本的 glibc，这一版建议直接使用 Luckfox SDK 自带的交叉工具链，而不是宿主机上的通用 `aarch64-linux-gnu`。

- `camera` 单独在 `camera/build-aura-sdk` 下生成构建产物
- `camera_gateway` 单独在 `camera_gateway/build-aura-sdk` 下生成构建产物
- 两个子项目统一采用 `src/` 放置所有 `.cpp` 源文件，`include/` 放置头文件
- 源码目录只保留 `src`、`include`、`CMakeLists.txt` 等源文件

### 构建 camera

```bash
cd /home/vanilla/week4/camv3.5_hardenc

cmake -S camera -B camera/build-aura-sdk \
  -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/rv1126b-aarch64-linux-gnu.cmake \
  -DTOOLCHAIN_PREFIX=aarch64-rockchip1240-linux-gnu \
  -DTOOLCHAIN_BIN_DIR=/home/vanilla/sdk/tools/linux/toolchain/aarch64-rockchip1240-linux-gnu/bin \
  -DCMAKE_SYSROOT=/home/vanilla/sdk/tools/linux/toolchain/aarch64-rockchip1240-linux-gnu/aarch64-rockchip1240-linux-gnu/sysroot \
  -DROCKIT_ROOT=/home/vanilla/sdk/output/out/media_out

cmake --build camera/build-aura-sdk -j
```

### 构建 camera_gateway

```bash
cmake -S camera_gateway -B camera_gateway/build-aura-sdk \
  -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchains/rv1126b-aarch64-linux-gnu.cmake \
  -DTOOLCHAIN_PREFIX=aarch64-rockchip1240-linux-gnu \
  -DTOOLCHAIN_BIN_DIR=/home/vanilla/sdk/tools/linux/toolchain/aarch64-rockchip1240-linux-gnu/bin \
  -DCMAKE_SYSROOT=/home/vanilla/sdk/tools/linux/toolchain/aarch64-rockchip1240-linux-gnu/aarch64-rockchip1240-linux-gnu/sysroot

cmake --build camera_gateway/build-aura-sdk -j
```

### 可部署产物

编译完成后，已经可以直接使用整理好的板端产物目录：

```text
dist-aura-sdk/
├─ camera
└─ camera_gateway
```

## 运行方式

### 1. 启动网关

```bash
./camera_gateway/build-aura-sdk/camera_gateway
```

### 2. 启动采集端

```bash
./camera/build-aura-sdk/camera
```

说明：

- 当前代码中采集端默认连接 `127.0.0.1:8080`
- 因此采集端和网关需要运行在同一台 Linux 主机上
- 板子上如需手工运行，可能需要：

```bash
export LD_LIBRARY_PATH=/usr/lib:/lib:$LD_LIBRARY_PATH
```

### 3. VLC 播放

在 VLC 中打开网络串流：

```text
http://<Linux主机IP>:8080/
```


## 与软编码版的差异

- 保留了 `camera_gateway` 和 TCP 帧协议，方便直接和软编码版做对照
- 保留了 `V4L2 + RingBuffer + 编码发送线程` 的整体结构
- 主要变化集中在 `camera/src/H264Encoder.cpp`
- 从 `x264` 改为 Rockchip `VENC` 后，不再依赖 `libx264`

## 已知限制

- 当前播放方式仍然是 `HTTP + 裸 H.264`，兼容性不如 `RTSP/RTP` 或 `MPEG-TS`
- 摄像头路径固定为 `/dev/video13`
- 分辨率固定为 `1920x1080`
- 采集端默认连接 `127.0.0.1:8080`
- 当前仍然保留逐帧发送日志，压测时会对性能有一定干扰
- 编码器依赖 Luckfox Aura SDK 提供的 Rockchip 多媒体库，平台耦合明显

## 后续可优化方向

- 支持配置化 IP、端口、分辨率和帧率
- 改造为 `RTSP` 或 `MPEG-TS`，提高播放器兼容性
- 增加统计项，输出软硬编码版本的 CPU、内存、丢帧率对比
- 继续下探 `VI -> VENC` 直连链路，减少用户态复制
- 补充日志系统和更完整的错误处理
