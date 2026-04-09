#include "CameraDevice.h"
#include "H264Encoder.h"
#include "IspController.h"
#include "RingBuffer.h"
#include <iostream>
#include <thread>
#include <atomic>
#include <vector>
#include <unistd.h>
#include <sys/socket.h> 
#include <arpa/inet.h>  
#include <csignal>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <string>

std::atomic<bool> is_running(true);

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

static bool send_framed_packet(int sock, const std::vector<uint8_t>& packet) {
    uint32_t payload_size = static_cast<uint32_t>(packet.size());
    uint32_t net_payload_size = htonl(payload_size);

    if (!send_all(sock, reinterpret_cast<uint8_t*>(&net_payload_size), sizeof(net_payload_size))) {
        return false;
    }

    return send_all(sock, packet.data(), packet.size());
}

int main() {
    signal(SIGPIPE, SIG_IGN);

    std::cout << " 流媒体发送端启动！(底层驱动：多平面架构 NV12)" << std::endl;

    const char* iq_dir_env = std::getenv("CAMV3_IQ_DIR");
    std::string iq_dir = iq_dir_env != nullptr ? iq_dir_env : "/etc/iqfiles";

    int sensor_id = 0;
    const char* sensor_id_env = std::getenv("CAMV3_SENSOR_ID");
    if (sensor_id_env != nullptr) {
        sensor_id = std::atoi(sensor_id_env);
    }

    IspController isp(sensor_id, 30, iq_dir);
    if (!isp.start()) {
        std::cerr << " AIQ 未能启动，继续使用当前 ISP 状态。" << std::endl;
    }

    CameraDevice camera;
    camera.initCamera();
    camera.startStream();

    H264Encoder encoder(camera.getWidth(), camera.getHeight(), 30);
    
    int frame_size = static_cast<int>(camera.getPackedFrameSize());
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
            is_running = false; 
            return; 
        }

        struct sockaddr_in serv_addr{};
        serv_addr.sin_family = AF_INET;
        serv_addr.sin_port = htons(8080); 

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

            if (!is_running) {
                break;
            }

            if (encoder.encode(yuv_frame.data(), h264_packet)) {
                frame_count++;
                
                if (!h264_packet.empty()) {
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

    std::vector<uint8_t> wakeup_frame(frame_size, 0);
    ring_buffer.push(wakeup_frame.data(), wakeup_frame.size());

    capture_thread.join();
    encode_thread.join();

    std::cout << " 视频流已成功发射 " << std::endl;
    return 0;
}
