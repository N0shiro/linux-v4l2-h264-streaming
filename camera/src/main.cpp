#include "CameraDevice.h"
#include "H264Encoder.h"
#include "RingBuffer.h"
#include <iostream>
#include <thread>
#include <atomic>
#include <vector>
#include <unistd.h>
#include <sys/socket.h> // Socket 核心组件
#include <arpa/inet.h>  // IP 地址转换工具
#include <csignal>
#include <cerrno>
#include <cstdint>

// 全局标志位，用来安全地关停多线程
std::atomic<bool> is_running(true);

//  TCP 是字节流，不保证一次 send 就能完整发出整包。
//  这里补一个“发到完整为止”的函数，彻底消除短写导致的码流截断。
static bool send_all(int sock, const uint8_t* data, size_t size) {
    size_t total_sent = 0;

    while (total_sent < size) {
        ssize_t sent = send(sock, data + total_sent, size - total_sent, MSG_NOSIGNAL);

        if (sent > 0) {
            total_sent += static_cast<size_t>(sent);
            continue;
        }

        if (sent < 0 && errno == EINTR) {
            continue;
        }

        if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            usleep(1000);
            continue;
        }

        return false;
    }

    return true;
}

//  每帧前加 4 字节长度前缀，网关才能从 TCP 字节流里准确恢复“完整一帧”。
static bool send_framed_packet(int sock, const std::vector<uint8_t>& packet) {
    uint32_t payload_size = static_cast<uint32_t>(packet.size());
    uint32_t net_payload_size = htonl(payload_size);

    if (!send_all(sock, reinterpret_cast<uint8_t*>(&net_payload_size), sizeof(net_payload_size))) {
        return false;
    }

    return send_all(sock, packet.data(), packet.size());
}

int main() {
    //  忽略 SIGPIPE，避免网关异常断开时 send 直接把当前进程打死。
    signal(SIGPIPE, SIG_IGN);

    std::cout << " 流媒体发送端启动！" << std::endl;

    // 1. 初始化底层
    CameraDevice camera;
    camera.initCamera();
    camera.startStream();

    H264Encoder encoder(640, 480, 30);
    
    // 2. 在内存中挖一个能装 5 帧画面的水池 (YUV420P 一帧是 460800 字节)
    //YUV格式，每四个像素共享一个 U 和一个 V 分量，所以总大小N+1/4N+1/4=3/2N
    int frame_size = 640 * 480 * 3 / 2;
    RingBuffer ring_buffer(5, frame_size); 

    std::thread capture_thread([&]() {
        unsigned char* yuv_tmp = new unsigned char[frame_size]; 
        
        while (is_running) {
            if (camera.captureFrame(yuv_tmp)) {
                ring_buffer.push(yuv_tmp, frame_size);
            }
        }
        delete[] yuv_tmp;
        std::cout << " 采集线程安全退出。" << std::endl;
    });

    std::thread encode_thread([&]() {
        std::vector<uint8_t> yuv_frame;    
        std::vector<uint8_t> h264_packet; 
        int frame_count = 0;

    
        int sock = socket(AF_INET, SOCK_STREAM, 0); 
        if (sock < 0) {
            std::cerr << " 创建 Socket 失败！" << std::endl;
            is_running = false; // 触发全局关机
            return; // 线程里绝对不能 return -1，只能 return void！
        }

        //  这里补零初始化，避免 sockaddr_in 内部未初始化字节带来偶发问题
        struct sockaddr_in serv_addr{};
        serv_addr.sin_family = AF_INET;
        serv_addr.sin_port = htons(8080); // 瞄准网关

        if (inet_pton(AF_INET, "127.0.0.1", &serv_addr.sin_addr) <= 0) {
            std::cerr << " IP 地址无效！" << std::endl;
            close(sock);
            is_running = false;
            return;
        }

        std::cout << " 正在请求连接边缘网关 8080 端口..." << std::endl;
        if (connect(sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
            std::cerr << " 连接网关失败！请确认网关已启动！" << std::endl;
            close(sock);
            is_running = false;
            return;
        }
        std::cout << " 成功连上边缘网关 " << std::endl;

    
        while (is_running) {

            ring_buffer.pop(yuv_frame);

            // 如果主线程正在关机，这里被假帧唤醒后直接退出，不再继续编码/发送。
            if (!is_running) {
                break;
            }

            if (encoder.encode(yuv_frame.data(), h264_packet)) {
                frame_count++;
                
                if (!h264_packet.empty()) {
                    //  改为“长度前缀 + 完整发送”，保证网关能精确恢复帧边界。
                    bool ok = send_framed_packet(sock, h264_packet);
                    
                    if (!ok) {
                        std::cerr << " 发送失败 " << std::endl;
                        break; 
                    }
                    std::cout << " 成功发出第 " << frame_count << " 帧 | 大小: " 
                              << h264_packet.size() << " 字节" << std::endl;
                }
            }
        }

        close(sock);
        std::cout << " 编码与发送线程安全退出。" << std::endl;
        is_running = false;
    });


    signal(SIGINT, [](int) {
        std::cout << "\n 接收到 Ctrl+C 指令 " << std::endl;
        is_running = false; 
    });

    std::cout << " 按 Ctrl+C 退出" << std::endl;
    
    while (is_running) {
        sleep(1); 
    }

    // [修改说明] 原来 push(dummy, 1) 只能写入 1 个字节，无法构成完整假帧。
    // [修改说明] 这里改成推一个“完整大小的空白帧”，目的只是安全唤醒 pop，不是继续推流。
    std::vector<uint8_t> wakeup_frame(frame_size, 0);
    ring_buffer.push(wakeup_frame.data(), wakeup_frame.size());

    capture_thread.join();
    encode_thread.join();

    std::cout << " 视频流已成功发射 " << std::endl;
    return 0;
}
