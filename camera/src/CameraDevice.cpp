#include "CameraDevice.h"

// 构造函数
CameraDevice::CameraDevice():fd(-1){
    std::cout << "CameraDevice 初始化 " << std::endl;
    
    // 1. 切换到 ISP 输出节点
    fd = open("/dev/video13", O_RDWR);
    if (fd < 0) {
        std::cerr << "摄像头打开失败。请检查是否使用 root 权限运行！" << std::endl;
        perror("error");
        exit(EXIT_FAILURE);
    }
    std::cout << "成功握手，文件描述符 fd = " << fd << std::endl;
    
    struct v4l2_capability cap;
    if (ioctl(fd, VIDIOC_QUERYCAP, &cap) < 0) {
        std::cerr << "查询摄像头能力失败。" << std::endl;
        perror("error");
        close(fd);
        exit(EXIT_FAILURE);
    }
    
    // 2. 检查多平面 (MPLANE) 捕捉能力
    if ((cap.capabilities & V4L2_CAP_VIDEO_CAPTURE_MPLANE) == 0){
        std::cerr << "设备不支持视频捕捉或非多平面(Multiplanar)架构。" << std::endl;
        close(fd);
        exit(EXIT_FAILURE);
    }
    std::cout << "硬件摄像头驱动: " << cap.driver << std::endl;
}

CameraDevice::~CameraDevice(){
    if (fd >= 0) {
        close(fd);
        std::cout << "CameraDevice 已安全关闭。" << std::endl;
    }
    delete[] buffers; // 释放缓冲区数组
}

void CameraDevice::initCamera() {
    std::cout << "正在初始化多平面摄像头..." << std::endl;
    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof(fmt)); 
    
    // 3. 配置为多平面格式
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; 
    fmt.fmt.pix_mp.width = 1920;  // 1080P 宽度
    fmt.fmt.pix_mp.height = 1080; // 1080P 高度
    fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12; // NV12 格式
    fmt.fmt.pix_mp.field = V4L2_FIELD_ANY; 

    if (ioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
        std::cerr << "设置摄像头格式失败。" << std::endl;
        perror("error");
        close(fd);
        exit(EXIT_FAILURE);
    }

    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof(req)); 
    req.count = 4; 
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; // 多平面缓冲
    req.memory = V4L2_MEMORY_MMAP; 
    
    if (ioctl(fd, VIDIOC_REQBUFS, &req) < 0) {
        std::cerr << "请求缓冲区失败。" << std::endl;
        perror("error");
        close(fd);
        exit(EXIT_FAILURE);
    }
    
    bufferCount = req.count; 
    buffers = new VideoBuffer[bufferCount]; 
    
    for (int i = 0 ; i < bufferCount ;++i){
        struct v4l2_buffer buf;
        struct v4l2_plane planes[1]; // 4. 必须定义平面数组
        
        memset(&buf, 0, sizeof(buf));
        memset(planes, 0, sizeof(planes));
        
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i; 
        buf.m.planes = planes; // 绑定平面指针
        buf.length = 1;        // NV12 在此驱动中占用 1 个平面

        if (ioctl(fd, VIDIOC_QUERYBUF, &buf) < 0) {
            std::cerr << "查询缓冲区失败。" << std::endl;
            perror("error");
            close(fd);
            exit(EXIT_FAILURE);
        }

        buffers[i].length = buf.m.planes[0].length; 
        buffers[i].start = mmap(NULL, buf.m.planes[0].length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, buf.m.planes[0].m.mem_offset); 
        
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
    std::cout << " 4个多平面缓冲区内存映射完毕，并已入队！" << std::endl;
}

void CameraDevice::startStream() {
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    
    if (ioctl(fd, VIDIOC_STREAMON, &type) < 0) {
        std::cerr << "开启视频流失败！" << std::endl;
        exit(EXIT_FAILURE);
    }
    std::cout << " ISP 硬件加速视频流已启动！" << std::endl;
}

bool CameraDevice::captureFrame(unsigned char* out_yuv) {
    struct v4l2_buffer buf;
    struct v4l2_plane planes[1];
    
    memset(&buf, 0, sizeof(buf));
    memset(planes, 0, sizeof(planes));
    
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    buf.memory = V4L2_MEMORY_MMAP;
    buf.m.planes = planes;
    buf.length = 1;

    fd_set fds; FD_ZERO(&fds); FD_SET(fd, &fds);
    struct timeval tv; tv.tv_sec = 2; tv.tv_usec = 0;
    int r = select(fd + 1, &fds, NULL, NULL, &tv);
    if (r <= 0) {
        std::cerr << " 抓图超时或出错！" << std::endl;
        return false;
    }

    if (ioctl(fd, VIDIOC_DQBUF, &buf) < 0) return false;

    // 5. 零拷贝：直接把完美的 NV12 数据复制到水池
    memcpy(out_yuv, buffers[buf.index].start, buf.m.planes[0].bytesused);

    if (ioctl(fd, VIDIOC_QBUF, &buf) < 0) return false;

    return true;
}