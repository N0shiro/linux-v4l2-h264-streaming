#include "H264Encoder.h"
#include <iostream>
#include <cstring>
#include <cstdlib> // 为了使用 exit()

H264Encoder::H264Encoder(int w, int h, int fps) : width(w), height(h), encoder(nullptr) {
    x264_param_t param;
    
    if (x264_param_default_preset(&param, "ultrafast", "zerolatency") < 0) {
        std::cerr << " 设置 x264 preset 失败！" << std::endl;
        exit(EXIT_FAILURE);
    }

    param.i_width = width;
    param.i_height = height;
    param.i_fps_num = fps;         
    param.i_fps_den = 1;           
    param.i_csp = X264_CSP_NV12;   // <--- 核心修改：接收 NV12 格式
    param.b_repeat_headers = 1;    
    param.i_keyint_max = fps;      
    param.b_annexb = 1;
    param.b_vfr_input = 0;
    param.i_keyint_min = fps;
    param.i_threads = 1;

    if (x264_param_apply_profile(&param, "baseline") < 0) {
        std::cerr << " 应用 x264 baseline profile 失败！" << std::endl;
        exit(EXIT_FAILURE);
    }

    encoder = x264_encoder_open(&param);
    if (!encoder) {
        std::cerr << "x264 编码器打开失败" << std::endl;
        exit(EXIT_FAILURE);
    }

    x264_picture_alloc(&pic_in, param.i_csp, width, height);
    pic_in.i_pts = 0; 
    
    std::cout << "  编码器组装完毕 (已适配 NV12 格式)" << std::endl;
}

H264Encoder::~H264Encoder() {
    if (encoder) {
        x264_picture_clean(&pic_in); 
        x264_encoder_close(encoder); 
        std::cout << " 编码器已结束" << std::endl;
    }
}

bool H264Encoder::encode(unsigned char* yuv_data, std::vector<uint8_t>& out_h264) {
    out_h264.clear(); 

    int y_size = width * height;
    int uv_size = y_size / 2; // NV12 的 UV 平面大小正好是 Y 平面的一半

    // 直接塞入 Y 箱子和 UV 交错箱子
    memcpy(pic_in.img.plane[0], yuv_data, y_size);                       
    memcpy(pic_in.img.plane[1], yuv_data + y_size, uv_size);              

    pic_in.i_pts++; 

    x264_nal_t* nals = nullptr; 
    int i_nals = 0;             
    
    int frame_size = x264_encoder_encode(encoder, &nals, &i_nals, &pic_in, &pic_out);

    if (frame_size < 0) {
        std::cerr << " 编码失败" << std::endl;
        return false;
    }

    if (frame_size > 0) {
        for (int i = 0; i < i_nals; ++i) {
            out_h264.insert(out_h264.end(), nals[i].p_payload, nals[i].p_payload + nals[i].i_payload);
        }
    }
    return true;
}