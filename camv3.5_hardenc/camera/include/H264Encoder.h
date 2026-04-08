#pragma once
#include <stdint.h>
#include <vector>
#include <array>

extern "C" {
#include <rk_mpi_sys.h>
#include <rk_mpi_mb.h>
#include <rk_mpi_venc.h>
}

class H264Encoder {
public:
    H264Encoder(int width, int height, int fps);
    ~H264Encoder();

    bool encode(unsigned char* yuv_data, std::vector<uint8_t>& out_h264);

private:
    bool initEncoder();
    void destroyEncoder();

    int width;
    int height;
    int fps;
    int channel_id;
    bool sys_initialized;
    bool channel_created;
    uint64_t pts;
    std::array<VENC_PACK_S, 8> packs;
    VENC_STREAM_S stream;
};
