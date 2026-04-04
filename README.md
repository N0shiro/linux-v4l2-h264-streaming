# camv3.5

一个基于 Linux V4L2、x264、TCP 和 epoll 的实时视频采集与分发项目。

项目目标是完成一条从摄像头采集、图像格式转换、H.264 编码、TCP 传输，到网关分发和 VLC 播放的完整链路，重点放在底层能力、实时性控制和网络传输稳定性上。

## 项目亮点

- 使用 `V4L2 + mmap` 完成 Linux 摄像头采集，减少用户态与内核态之间的数据拷贝
- 手写 `YUYV -> YUV420P` 转换逻辑，适配 `x264` 编码输入
- 使用 `x264` 实现低延迟 H.264 编码，参数偏向实时流场景
- 通过“双线程 + RingBuffer”解耦采集与编码发送，缓解处理链路阻塞
- 自定义 `4 字节长度前缀 + 帧数据` 协议，解决 TCP 粘包、半包和帧边界恢复问题
- 网关基于 `epoll` 实现事件驱动接入，支持多客户端拉流
- 通过独立发送队列、关键帧缓存和慢客户端清理，提升播放稳定性

## 技术栈

- C++
- Linux / Ubuntu
- V4L2
- mmap
- x264
- TCP Socket
- epoll
- VLC

## 系统架构

```mermaid
flowchart LR
    A["USB 摄像头 /dev/video0"] --> B["V4L2 采集"]
    B --> C["YUYV -> YUV420P"]
    C --> D["x264 编码 H.264"]
    D --> E["RingBuffer 解耦"]
    E --> F["TCP 发送<br/>4字节长度 + 帧数据"]
    F --> G["epoll 网关"]
    G --> H["HTTP / video/h264"]
    H --> I["VLC 播放"]
```

## 核心设计

### 1. 采集层：V4L2 + mmap

采集端通过 `/dev/video0` 获取摄像头数据，使用以下 V4L2 能力建立采集链路：

- `VIDIOC_QUERYCAP` 查询设备能力
- `VIDIOC_S_FMT` 设置输出格式为 `YUYV 640x480`
- `VIDIOC_REQBUFS` 申请缓冲区
- `mmap` 将内核缓冲区映射到用户态
- `VIDIOC_QBUF / VIDIOC_DQBUF` 循环取帧
- `VIDIOC_STREAMON` 启动采集

这样设计的原因是 `mmap` 比直接 `read()` 更高效，更适合实时视频场景。

### 2. 编码层：YUV 转换 + x264

由于摄像头输出格式为 `YUYV`，而 `x264` 更适合处理 `YUV420P`，项目中手动完成了像素格式转换。

编码部分采用以下思路：

- `preset = ultrafast`
- `tune = zerolatency`
- `profile = baseline`
- 每秒至少生成一个关键帧
- 开启 `repeat_headers`
- 使用 `Annex B` 输出格式

这组参数的目标是降低编码延迟，并提高 VLC 对裸 H.264 流的兼容性。

### 3. 解耦层：双线程 + RingBuffer

采集端采用生产者-消费者模型：

- 采集线程负责持续抓帧
- 编码发送线程负责从缓冲区取帧、压缩并发送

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
camv3.5/
├─ camera/
│  ├─ include/
│  ├─ src/
│  ├─ build/              
│  └─ CMakeLists.txt
├─ camera_gateway/
│  ├─ include/
│  ├─ src/
│  ├─ build/              
│  └─ CMakeLists.txt
└─ README.md
```

## 运行环境

- Ubuntu 20.04 / 22.04
- CMake 3.10+
- g++（支持 C++14）
- `libx264-dev`
- VLC
- 可识别为 `/dev/video0` 的 USB 摄像头

如果运行在 VMware 中，需要先将宿主机摄像头透传到虚拟机。

## 依赖安装

```bash
sudo apt update
sudo apt install -y build-essential cmake libx264-dev vlc
```

## 构建方式

项目采用分别构建的方式：

- `camera` 单独在 `camera/build` 下生成构建产物
- `camera_gateway` 单独在 `camera_gateway/build` 下生成构建产物
- 两个子项目统一采用 `src/` 放置所有 `.cpp` 源文件，`include/` 放置头文件
- 源码目录只保留 `src`、`include`、`CMakeLists.txt` 等源文件

### 构建 camera

```bash
cmake -S camera -B camera/build
cmake --build camera/build -j
```

### 构建 camera_gateway

```bash
cmake -S camera_gateway -B camera_gateway/build
cmake --build camera_gateway/build -j
```

## 运行方式

### 1. 启动网关

```bash
./camera_gateway/build/camera_gateway
```

### 2. 启动采集端

```bash
./camera/build/camera
```

说明：

- 当前代码中采集端默认连接 `127.0.0.1:8080`
- 因此采集端和网关需要运行在同一台 Linux 主机上

### 3. VLC 播放

在 VLC 中打开网络串流：

```text
http://<Linux主机IP>:8080/
```


## 已知限制

- 当前播放方式是 `HTTP + 裸 H.264`，兼容性不如 `RTSP/RTP` 或 `MPEG-TS`
- 摄像头路径固定为 `/dev/video0`
- 分辨率固定为 `640x480`
- 采集端默认连接 `127.0.0.1:8080`
- 未集成音频链路

## 后续可优化方向

- 支持配置化 IP、端口、分辨率和帧率
- 改造为 `RTSP` 或 `MPEG-TS`，提高播放器兼容性
- 补充日志系统和更完整的错误处理
- 部署至嵌入式linux环境
