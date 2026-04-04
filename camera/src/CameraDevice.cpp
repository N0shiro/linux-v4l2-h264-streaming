#include "CameraDevice.h"
// #include <iostream>
// #include <fcntl.h>    // 包含 open 等系统调用
// #include <unistd.h>   // 包含 close 等系统调用
// #include <cerrno>     // 包含错误码
// #include <cstdio>     // 包含 perror

// 终极像素分拣器：YUYV -> YUV420P
void yuyv_to_yuv420p(const unsigned char *in_yuyv, unsigned char *out_yuv420p, int width, int height) {
    // 1. 划分三大箱子的起始地址
    // Y 箱子：从头开始，大小是 width * height
    unsigned char *y_plane = out_yuv420p; 
    // U 箱子：紧挨着 Y 箱子的末尾，大小是 width * height / 4
    unsigned char *u_plane = out_yuv420p + (width * height); 
    // V 箱子：紧挨着 U 箱子的末尾
    unsigned char *v_plane = out_yuv420p + (width * height) + (width * height / 4); 

    int in_idx = 0; // 读取 YUYV 数组的索引

    // 2. 遍历图像的每一行和每一列
    for (int i = 0; i < height; ++i) {          // 遍历行 (0 到 479)
        for (int j = 0; j < width; j += 2) {    // 遍历列，每次跳 2 步 (处理 2 个像素)
            
            // 从传送带上连续拿下 4 个字节 (Y0, U0, Y1, V0)
            unsigned char y0 = in_yuyv[in_idx++];
            unsigned char u  = in_yuyv[in_idx++];
            unsigned char y1 = in_yuyv[in_idx++];
            unsigned char v  = in_yuyv[in_idx++];

            y_plane[i * width + j]     = y0;
            y_plane[i * width + j + 1] = y1;

            // 动作 B：把 U 和 V 扔进对应的箱子
            // 核心规则：YUV420 要求 4 个像素共用一组 UV
            // 只在偶数行 (i % 2 == 0) 收集 UV
            if (i % 2 == 0) {
                // 计算 UV 在 U/V 箱子里的精确位置
                int uv_idx = (i / 2) * (width / 2) + (j / 2);
                u_plane[uv_idx] = u;
                v_plane[uv_idx] = v;
            }
        }
    }
}

CameraDevice::CameraDevice():fd(-1){
    std::cout << "CameraDevice 初始化 " << std::endl;
    fd = open("/dev/video0", O_RDWR);
    if (fd < 0) {
        std::cerr << "摄像头打开失败。" << std::endl;
        perror("error");
        exit(EXIT_FAILURE);
    }
    std::cout << "成功握手，文件描述符 fd = " << fd << std::endl;
    struct v4l2_capability cap;//创建空白户口本
    if (ioctl(fd, VIDIOC_QUERYCAP, &cap) < 0) {//查fd户口本存到cap
        std::cerr << "查询摄像头能力失败。" << std::endl;
        perror("error");
        close(fd);
        exit(EXIT_FAILURE);}
    if ((cap.capabilities & V4L2_CAP_VIDEO_CAPTURE)==0){
        std::cerr << "设备不支持视频捕捉。" << std::endl;
        close(fd);
        exit(EXIT_FAILURE);
    }
    std::cout << "摄像头驱动: " << cap.driver << std::endl;
}
CameraDevice::~CameraDevice(){
    if (fd >= 0) {
        close(fd);
        std::cout << "CameraDevice 已安全关闭。" << std::endl;
    }
    delete[] buffers; // 释放缓冲区数组
}

void CameraDevice::initCamera() {
    std::cout << "正在初始化摄像头..." << std::endl;
    struct v4l2_format fmt ;
    memset(&fmt, 0, sizeof(fmt)); // 清空结构体
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE; // 指定视频捕捉类型
    fmt.fmt.pix.width = 640; // 设置宽度
    fmt.fmt.pix.height = 480; // 设置高度
    fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV; // 设置像素格式
    fmt.fmt.pix.field = V4L2_FIELD_NONE; // 设置扫描方式
    if (ioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
        std::cerr << "设置摄像头格式失败。" << std::endl;
        perror("error");
        close(fd);
        exit(EXIT_FAILURE);
    }

    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof(req)); // 清空结构体
    req.count = 4; // 请求 4 个缓冲区
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE; // 指定缓冲区
    req.memory = V4L2_MEMORY_MMAP; // 指定内存映射
    if (ioctl(fd, VIDIOC_REQBUFS, &req) < 0) {
        std::cerr << "请求缓冲区失败。" << std::endl;
        perror("error");
        close(fd);
        exit(EXIT_FAILURE);}
    int bufferCount = req.count; // 保存缓冲区数量
    buffers = new VideoBuffer[bufferCount]; // 分配缓冲区数组
    
    for (int i = 0 ; i < bufferCount ;++i){
        struct v4l2_buffer buf;
        memset(&buf, 0, sizeof(buf));
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i; // 告诉内核你要查询/操作第几个盘子

        if (ioctl(fd, VIDIOC_QUERYBUF, &buf) < 0) {
            std::cerr << "查询缓冲区失败。" << std::endl;
            perror("error");
            close(fd);
            exit(EXIT_FAILURE);
        }

        buffers[i].length = buf.length; // 保存缓冲区长度
        buffers[i].start = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, buf.m.offset); // 内存映射
        if (buffers[i].start == MAP_FAILED) {
            std::cerr << "内存映射失败。" << std::endl;
            perror("error");
            close(fd);
            exit(EXIT_FAILURE);
        }
        if (ioctl(fd, VIDIOC_QBUF, &buf) < 0) {
            std::cerr << "缓冲区入队 (QBUF) 失败。" << std::endl;
            perror("error");
            close(fd);
            exit(EXIT_FAILURE);
        }
    }
    std::cout << " 4个缓冲区内存映射完毕，并已入队！" << std::endl;
}

void CameraDevice::startStream() {
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    
    // 调用 ioctl 传入 VIDIOC_STREAMON 和 &type
    if (ioctl(fd, VIDIOC_STREAMON, &type) < 0) {
        // 报错并退出
    }
    std::cout << " 摄像头已通电开机！视频流开始涌入..." << std::endl;
}

// 外部提前准备好用来装 YUV 数据的空数组 out_yuv
bool CameraDevice::captureFrame(unsigned char* out_yuv) {
    struct v4l2_buffer buf;
    memset(&buf, 0, sizeof(buf));
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;

    // 1. 设置 2 秒超时防死锁雷达
    fd_set fds; FD_ZERO(&fds); FD_SET(fd, &fds);//获取脏乱差描述符名单，清空，填入摄像头fd
    struct timeval tv; tv.tv_sec = 2; tv.tv_usec = 0;
    int r = select(fd + 1, &fds, NULL, NULL, &tv);
    if (r <= 0) {
        std::cerr << " 抓图超时或出错！" << std::endl;
        return false;
    }

    // 2. 出队 (DQBUF)
    if (ioctl(fd, VIDIOC_DQBUF, &buf) < 0) return false;

    // 3. 撕裂像素 ，把结果写到 out_yuv 
    yuyv_to_yuv420p((unsigned char*)buffers[buf.index].start, out_yuv, 640, 480);

    // 4. 入队还盘子 (QBUF)
    if (ioctl(fd, VIDIOC_QBUF, &buf) < 0) return false;

    return true;
}

