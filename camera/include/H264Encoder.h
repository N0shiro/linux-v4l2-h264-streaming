#pragma once
#include <stdint.h>
#include <vector>

// 极其重要：告诉 C++ 编译器，这里面是纯 C 语言的库，别瞎改函数名！
extern "C" {
#include <x264.h>
}

class H264Encoder {
public:
    // 构造函数：告诉编码器画面的宽、高和帧率
    H264Encoder(int width, int height, int fps);
    ~H264Encoder();

    // 核心压缩魔法：传入 YUV420P 数组，输出 H.264 压缩包 (NALU)
    bool encode(unsigned char* yuv_data, std::vector<uint8_t>& out_h264);

private:
    int width;
    int height;
    
    // x264 的三大核心组件
    x264_t* encoder;          // 编码器心脏（句柄）
    x264_picture_t pic_in;    // 输入画板（装我们的 YUV 数据）
    x264_picture_t pic_out;   // 输出画板（装压缩后的参数，暂不深究）
    
};