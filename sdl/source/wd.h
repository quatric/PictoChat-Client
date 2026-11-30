#pragma once
/* The part of the Wii's WD (DS wireless driver) API that ds_room.c uses,
 * done in wd_linux.c over a Wi-Fi adapter in monitor mode: beacons, joining
 * (authentication and association), and DS MP frames with their replies.
 * Buffers keep the Wii's layout, so ds_room.c and ds_awc.c work unchanged. */
#include "platform.h"

enum { DSCommunications = 3 };

typedef struct {
    u8 MAC[6];
} WDInfo;

typedef struct {
    struct {
        u16 connectionTimeout; /* seconds without replies before a DS is dropped */
        u16 beaconPeriod;      /* TU (1024 us) */
        u16 maxNodes;
        u16 channel;
    } mpParent;
} WD_Config;

/* < 0 on failure; wd_error() says why */
int WD_Init(int mode);
const char *wd_error(int code);
int WD_Deinit(void);
int WD_GetInfo(WDInfo *info);
int WD_SetConfig(WD_Config *config, u64 mask);
/* The PictoChat game info after the Nintendo tag's first 8 bytes: the
 * ds_beacon struct of ds_room.c, in host byte order */
int WD_ChangeBeacon(u32 vtsf, u8 *data, u32 size);
int WD_ChangeVTSF(u16 vtsf);
int WD_SetLinkState(u32 state);
int WD_GetLinkState(void);
/* An MP frame: data starts with the WM header as a big endian u16 (as on the
 * Wii); conf[6..7] is each child's reply size and conf[8..9] the children to
 * poll, both big endian */
int WD_MpSendFrame(u8 *data, u32 size, u8 *conf, u32 conf_size);
/* Blocks until the replies to an MP frame are in (see awc_on_frame); -1 once closed */
int WD_ReceiveFrame(u8 *data, u32 size);
/* Blocks until a DS joins (type 0) or leaves (type 1): s32 type at 0, MAC at
 * 8, AID big endian at 0xE. 0, or -1 once closed */
int WD_RecvNotification(u8 *data, u32 size);
