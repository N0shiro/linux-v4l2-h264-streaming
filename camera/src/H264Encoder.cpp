#include "H264Encoder.h"
#include <iostream>
#include <cstring>
#include <cstdlib> // 为了使用 exit()

H264Encoder::H264Encoder(int w, int h, int fps) : width(w), height(h), encoder(nullptr) {
    x264_param_t param;
    
    // 1. 初始化参数表
    // preset="ultrafast" 极速编码 降低 CPU 消耗
    // tune="zerolatency" 零延迟 不缓存画面
    if (x264_param_default_preset(&param, "ultrafast", "zerolatency") < 0) {
        std::cerr << " 设置 x264 preset 失败！" << std::endl;
        exit(EXIT_FAILURE);
    }

    // 2. 填写硬性指标
    param.i_width = width;
    param.i_height = height;
    param.i_fps_num = fps;         // 帧率分子 (如 30)
    param.i_fps_den = 1;           // 帧率分母 (如 1)
    param.i_csp = X264_CSP_I420;   // 告诉它 YUV420P 格式
    param.b_repeat_headers = 1;    // 强制每个 I 帧带说明书
    param.i_keyint_max = fps;      // 强制每秒生成一个 I 帧

    // 强制输出 Annex B 起始码，方便 VLC 直接按 H.264 起始码识别 NALU
    param.b_annexb = 1;
    // 关闭可变帧率输入，减少播放器对时间轴的误判
    param.b_vfr_input = 0;
    // 固定关键帧最小间隔，避免关键帧间隔抖动影响新观众起播
    param.i_keyint_min = fps;
    // 实时流场景下固定单线程编码，减少乱序/延迟波动
    param.i_threads = 1;

    // 使用 baseline profile，优先提高 VLC 兼容性
    if (x264_param_apply_profile(&param, "baseline") < 0) {
        std::cerr << " 应用 x264 baseline profile 失败！" << std::endl;
        exit(EXIT_FAILURE);
    }

    // 3. 启动编码器心脏
    encoder = x264_encoder_open(&param);
    if (!encoder) {
        std::cerr << "x264 编码器打开失败" << std::endl;
        exit(EXIT_FAILURE);
    }

    // 4. 为输入画板分配内存空间
    x264_picture_alloc(&pic_in, param.i_csp, width, height);
    pic_in.i_pts = 0; // 初始化时间戳
    
    std::cout << "  编码器组装完毕" << std::endl;
}

H264Encoder::~H264Encoder() {
    if (encoder) {
        x264_picture_clean(&pic_in); // 销毁画板
        x264_encoder_close(encoder); // 关闭心脏
        std::cout << " 编码器已结束" << std::endl;
    }
}

bool H264Encoder::encode(unsigned char* yuv_data, std::vector<uint8_t>& out_h264) {
    out_h264.clear(); // 清空上次的垃圾

    
    int y_size = width * height;
    int u_size = y_size / 4;
    int v_size = y_size / 4;

    memcpy(pic_in.img.plane[0], yuv_data, y_size);                       // 塞入 Y 箱子
    memcpy(pic_in.img.plane[1], yuv_data + y_size, u_size);              // 塞入 U 箱子
    memcpy(pic_in.img.plane[2], yuv_data + y_size + u_size, v_size);     // 塞入 V 箱子

    pic_in.i_pts++; // 时间戳推进一帧


    x264_nal_t* nals = nullptr; // 用来接住吐出来的 NALU 数据包
    int i_nals = 0;             
    
   
    int frame_size = x264_encoder_encode(encoder, &nals, &i_nals, &pic_in, &pic_out);

    if (frame_size < 0) {
        std::cerr << " 编码失败" << std::endl;
        return false;
    }

    // 4. 将吐出来的所有 NALU 数据包，拼接装进 vector 容器里
    if (frame_size > 0) {
        for (int i = 0; i < i_nals; ++i) {
            out_h264.insert(out_h264.end(), nals[i].p_payload, nals[i].p_payload + nals[i].i_payload);
        }
    }
    return true;
}
