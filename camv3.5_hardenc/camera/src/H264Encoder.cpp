#include "H264Encoder.h"
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace {
constexpr int kStreamPackCount = 8;
constexpr int kDefaultBitrateKbps = 4096;
}

H264Encoder::H264Encoder(int w, int h, int frame_rate)
    : width(w),
      height(h),
      fps(frame_rate),
      channel_id(0),
      sys_initialized(false),
      channel_created(false),
      pts(0) {
    std::memset(&stream, 0, sizeof(stream));
    stream.pstPack = packs.data();
    stream.u32PackCount = kStreamPackCount;

    if (!initEncoder()) {
        std::cerr << "硬件 H.264 编码器初始化失败" << std::endl;
        std::exit(EXIT_FAILURE);
    }

    std::cout << "  编码器组装完毕 (Rockchip VENC / NV12)" << std::endl;
}

H264Encoder::~H264Encoder() {
    destroyEncoder();
    std::cout << " 编码器已结束" << std::endl;
}

bool H264Encoder::encode(unsigned char* yuv_data, std::vector<uint8_t>& out_h264) {
    out_h264.clear();

    MB_EXT_CONFIG_S ext_config;
    std::memset(&ext_config, 0, sizeof(ext_config));
    ext_config.pu8VirAddr = yuv_data;
    ext_config.pOpaque = yuv_data;
    ext_config.u64Size = static_cast<RK_U64>(width) * height * 3 / 2;

    MB_BLK buffer = RK_NULL;
    RK_S32 ret = RK_MPI_SYS_CreateMB(&buffer, &ext_config);
    if (ret != RK_SUCCESS) {
        std::cerr << " 创建编码输入缓冲失败: 0x" << std::hex << ret << std::dec << std::endl;
        return false;
    }

    VIDEO_FRAME_INFO_S frame;
    std::memset(&frame, 0, sizeof(frame));
    frame.stVFrame.pMbBlk = buffer;
    frame.stVFrame.u32Width = static_cast<RK_U32>(width);
    frame.stVFrame.u32Height = static_cast<RK_U32>(height);
    frame.stVFrame.u32VirWidth = static_cast<RK_U32>(width);
    frame.stVFrame.u32VirHeight = static_cast<RK_U32>(height);
    frame.stVFrame.enPixelFormat = RK_FMT_YUV420SP;
    frame.stVFrame.enCompressMode = COMPRESS_MODE_NONE;
    frame.stVFrame.u64PTS = pts++;

    ret = RK_MPI_VENC_SendFrame(channel_id, &frame, -1);
    RK_MPI_MB_ReleaseMB(buffer);
    if (ret != RK_SUCCESS) {
        std::cerr << " 发送硬件编码帧失败: 0x" << std::hex << ret << std::dec << std::endl;
        return false;
    }

    std::memset(packs.data(), 0, sizeof(VENC_PACK_S) * packs.size());
    std::memset(&stream, 0, sizeof(stream));
    stream.pstPack = packs.data();
    stream.u32PackCount = kStreamPackCount;

    ret = RK_MPI_VENC_GetStream(channel_id, &stream, -1);
    if (ret != RK_SUCCESS) {
        std::cerr << " 获取硬件编码输出失败: 0x" << std::hex << ret << std::dec << std::endl;
        return false;
    }

    for (RK_U32 i = 0; i < stream.u32PackCount; ++i) {
        void* packet_addr = RK_MPI_MB_Handle2VirAddr(stream.pstPack[i].pMbBlk);
        if (packet_addr == nullptr) {
            continue;
        }

        auto* packet_data = static_cast<uint8_t*>(packet_addr) + stream.pstPack[i].u32Offset;
        out_h264.insert(
            out_h264.end(),
            packet_data,
            packet_data + stream.pstPack[i].u32Len
        );
    }

    RK_MPI_VENC_ReleaseStream(channel_id, &stream);
    return true;
}

bool H264Encoder::initEncoder() {
    RK_S32 ret = RK_MPI_SYS_Init();
    if (ret != RK_SUCCESS) {
        std::cerr << " RK_MPI_SYS_Init 失败: 0x" << std::hex << ret << std::dec << std::endl;
        return false;
    }
    sys_initialized = true;

    VENC_CHN_ATTR_S attr;
    std::memset(&attr, 0, sizeof(attr));
    attr.stVencAttr.enType = RK_VIDEO_ID_AVC;
    attr.stVencAttr.u32Profile = H264E_PROFILE_BASELINE;
    attr.stVencAttr.enPixelFormat = RK_FMT_YUV420SP;
    attr.stVencAttr.u32MaxPicWidth = static_cast<RK_U32>(width);
    attr.stVencAttr.u32MaxPicHeight = static_cast<RK_U32>(height);
    attr.stVencAttr.u32PicWidth = static_cast<RK_U32>(width);
    attr.stVencAttr.u32PicHeight = static_cast<RK_U32>(height);
    attr.stVencAttr.u32VirWidth = static_cast<RK_U32>(width);
    attr.stVencAttr.u32VirHeight = static_cast<RK_U32>(height);
    attr.stVencAttr.u32StreamBufCnt = 3;
    attr.stVencAttr.u32BufSize = static_cast<RK_U32>(width * height * 3 / 2);

    attr.stRcAttr.enRcMode = VENC_RC_MODE_H264CBR;
    attr.stRcAttr.stH264Cbr.u32Gop = static_cast<RK_U32>(fps);
    attr.stRcAttr.stH264Cbr.u32BitRate = kDefaultBitrateKbps;
    attr.stRcAttr.stH264Cbr.fr32DstFrameRateDen = 1;
    attr.stRcAttr.stH264Cbr.fr32DstFrameRateNum = static_cast<RK_U32>(fps);
    attr.stRcAttr.stH264Cbr.u32SrcFrameRateDen = 1;
    attr.stRcAttr.stH264Cbr.u32SrcFrameRateNum = static_cast<RK_U32>(fps);

    ret = RK_MPI_VENC_CreateChn(channel_id, &attr);
    if (ret != RK_SUCCESS) {
        std::cerr << " RK_MPI_VENC_CreateChn 失败: 0x" << std::hex << ret << std::dec << std::endl;
        return false;
    }
    channel_created = true;

    VENC_RECV_PIC_PARAM_S recv_param;
    std::memset(&recv_param, 0, sizeof(recv_param));
    recv_param.s32RecvPicNum = -1;
    ret = RK_MPI_VENC_StartRecvFrame(channel_id, &recv_param);
    if (ret != RK_SUCCESS) {
        std::cerr << " RK_MPI_VENC_StartRecvFrame 失败: 0x" << std::hex << ret << std::dec << std::endl;
        return false;
    }

    RK_MPI_VENC_RequestIDR(channel_id, RK_TRUE);
    return true;
}

void H264Encoder::destroyEncoder() {
    if (channel_created) {
        RK_MPI_VENC_StopRecvFrame(channel_id);
        RK_MPI_VENC_DestroyChn(channel_id);
        channel_created = false;
    }

    if (sys_initialized) {
        RK_MPI_SYS_WaitFreeMB();
        RK_MPI_SYS_Exit();
        sys_initialized = false;
    }
}
