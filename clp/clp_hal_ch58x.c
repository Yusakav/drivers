/* CLP 的 CH58X 硬件实现（直接函数，无回调表）
 * 说明：API 名称按 WCH CH58x SDK 编写，未在真机上编译，请对照你工程里的 SDK 版本校对（见 README「需要你核对的点」）。 */
#include "CH58x_common.h"
/* 若本文件能看到工程的 OTA 宏，编译期校验布局一致（头文件名按你的工程包含，例如 ota_config.h） */
#include "clp.h"
#include "clp_hal.h"
#include "CH58xBLE_ROM.h"

#include "config.h"              /* TMOS_GetSystemClock / tmos_rand（BLE 库） */
#include <string.h>

/* ------------------------------------------------ 时间 */
uint32_t clp_hal_ms(void)
{
    uint32_t t = TMOS_GetSystemClock();

    /* 625us 单位 → ms：625/1000 = 5/8，拆成 32 位运算，避免 64 位除法库 */
    return (t / 8u) * 5u + ((t % 8u) * 5u) / 8u;
}

/* ------------------------------------------------ 系统 */
void clp_hal_reset(uint8_t mode)
{
    uint32_t irq;
    (void)mode;                                 /* 0/1 统一走软复位；需要看门狗复位自行替换 */
    SYS_DisableAllIrq(&irq);                    /* 与原 ota_reboot 一致 */
    SYS_ResetExecute();
    for (;;) {}
}

void clp_hal_get_uid(uint8_t uid[8])
{
    uint8_t mac[6];
    GetMACAddress(mac);
    for (int i = 0; i < 6; i++) uid[i] = mac[i];
    uid[6] = uid[7] = 0;
}

uint16_t clp_hal_chip_id(void) { return (uint16_t)(0x0500u | R8_CHIP_ID); }

uint8_t clp_hal_rst_reason(void)
{
    /* R8_RESET_STATUS[2:0]：0=软复位 1=上电 2=看门狗 3=外部复位 5=关机唤醒（按手册核对）
     * 映射到 CLP：0=POR 1=SW 2=WDT 3=PIN 4=SHUTDOWN唤醒 */
    switch (R8_RESET_STATUS & RB_RESET_FLAG) {
    case 0: return 1;
    case 1: return 0;
    case 2: return 2;
    case 3: return 3;
    case 5: return 4;
    default: return 0;
    }
}

/* ------------------------------------------------ CodeFlash
 * 擦写只允许落在 ImageB（暂存区）内，JumpIAP / ImageA / IAP / LIB 一律拒绝，防止协议 bug 变砖 */
#if CLP_F_OTA
int clp_hal_flash_read(uint32_t addr, void *buf, uint32_t n)
{
    memcpy(buf, (const void *)(uintptr_t)addr, n);          /* CodeFlash 映射在 0x0 起，可直接读，避免对齐要求 */
    return 0;
}

static int range_ok(uint32_t addr, uint32_t n)
{
    return addr >= CLP_STAGE_BASE && n <= CLP_STAGE_SIZE && addr - CLP_STAGE_BASE <= CLP_STAGE_SIZE - n;
}

int clp_hal_flash_erase(uint32_t addr, uint32_t n)
{
    if (!range_ok(addr, n)) return -1;
    return FLASH_ROM_ERASE(addr, n) ? -1 : 0;
}

/* 协议里的数据指针是字节对齐的，FLASH_ROM_WRITE 需要 4 字节对齐的源缓冲（与原 ota_write_data 一致），先中转 */
int clp_hal_flash_write(uint32_t addr, const void *buf, uint32_t n)
{
    static uint32_t wb[32];                                  /* 128B 对齐缓冲 */
    const uint8_t *s = (const uint8_t *)buf;
    if ((addr & 3u) || (n & 3u) || !range_ok(addr, n)) return -1;
    while (n) {
        uint32_t k = n > sizeof wb ? (uint32_t)sizeof wb : n;
        memcpy(wb, s, k);
        if (FLASH_ROM_WRITE(addr, wb, k)) return -1;
        addr += k; s += k; n -= k;
    }
    return 0;
}

/* 置 IAP 标志：与原 ota_write_image_flag 相同的格式 {flag, 0xFF, 0xFF, 0xFF}。
 * 也可以 -DCLP_IAP_COMMIT_FN=ota_protocol_request_iap_install 直接复用原函数。 */
#ifndef IMAGE_IAP_FLAG
#define IMAGE_IAP_FLAG 0x03u
#endif
int clp_hal_iap_commit(void)
{
#ifdef CLP_IAP_COMMIT_FN
    extern int CLP_IAP_COMMIT_FN(void);
    return CLP_IAP_COMMIT_FN();
#else
    static uint32_t flag_buf[1];
    uint8_t *b = (uint8_t *)flag_buf;
    b[0] = (uint8_t)IMAGE_IAP_FLAG; b[1] = b[2] = b[3] = 0xFFu;
    if (EEPROM_ERASE(CLP_DF_IAP_OFF, EEPROM_PAGE_SIZE) != 0) return -1;
    return EEPROM_WRITE(CLP_DF_IAP_OFF, flag_buf, sizeof flag_buf) != 0 ? -1 : 0;
#endif
}
#endif

/* ------------------------------------------------ DataFlash */
#if CLP_F_CFG
int clp_hal_df_read(uint32_t off, void *buf, uint32_t n)  { return EEPROM_READ(off, buf, n) ? -1 : 0; }
int clp_hal_df_erase(uint32_t off, uint32_t n)            { return EEPROM_ERASE(off, n) ? -1 : 0; }
int clp_hal_df_write(uint32_t off, const void *buf, uint32_t n) { return EEPROM_WRITE(off, (void *)buf, n) ? -1 : 0; }
#endif

/* ------------------------------------------------ 认证 */
#if CLP_F_AUTH
#include "clp_secret.h"                         /* 提供 const uint8_t CLP_SECRET_KEY[32]，不要提交到公开仓库 */
const uint8_t *clp_hal_auth_key(void) { return CLP_SECRET_KEY; }
/* 熵输入（协议栈会再与 UID/时钟/计数器做 SHA-256 混合）。
 * 我没法确认 CH582M 是否带硬件 TRNG（请查数据手册）：有的话把这里换成 TRNG 读数；
 * 没有的话，把 ADC 悬空引脚 / 温度传感器采样噪声、定时器计数器低位等填进 CLP_ENTROPY_EXTRA()。 */
#ifndef CLP_ENTROPY_EXTRA
#define CLP_ENTROPY_EXTRA() 0u
#endif
void clp_hal_rand(uint8_t *buf, uint8_t n)
{
    while (n) {
        uint32_t r = tmos_rand() ^ (uint32_t)(TMOS_GetSystemClock() * 2654435761u) ^ (uint32_t)CLP_ENTROPY_EXTRA();
        for (int i = 0; i < 4 && n; i++, n--) { *buf++ = (uint8_t)r; r >>= 8; }
    }
}
#endif

/* ------------------------------------------------ 故障转储（在异常入口调用 clp_ch58x_fault_record） */
#if CLP_F_DBG
static volatile struct { uint32_t magic, v[4]; } g_fault __attribute__((section(".noinit")));
void clp_ch58x_fault_record(uint32_t mcause, uint32_t mepc, uint32_t mtval, uint32_t sp)
{
    g_fault.v[0] = mcause; g_fault.v[1] = mepc; g_fault.v[2] = mtval; g_fault.v[3] = sp;
    g_fault.magic = 0xFA17D00Du;
}
int clp_hal_fault_dump(uint32_t out[4])
{
    if (g_fault.magic != 0xFA17D00Du) return -1;
    for (int i = 0; i < 4; i++) out[i] = g_fault.v[i];
    return 0;
}
#endif

#if defined(OTA_IMAGE_B_ADDR)
_Static_assert(CLP_APP_BASE   == OTA_IMAGE_A_ADDR, "CLP_APP_BASE != OTA_IMAGE_A_ADDR");
_Static_assert(CLP_STAGE_BASE == OTA_IMAGE_B_ADDR, "CLP_STAGE_BASE != OTA_IMAGE_B_ADDR");
_Static_assert(CLP_STAGE_SIZE == OTA_IMAGE_B_SIZE, "CLP_STAGE_SIZE != OTA_IMAGE_B_SIZE");
_Static_assert(CLP_DF_IAP_OFF == OTA_DATAFLASH_ADDR, "CLP_DF_IAP_OFF != OTA_DATAFLASH_ADDR");
#endif

/* DataFlash 布局交叉校验：工程里能看到这些宏时自动检查 CLP_DF_CFG_OFF 不压到别人的区域 */
#if CLP_F_CFG
#if defined(BLE_CFG_SNV_ADDR) && defined(BLE_CFG_SNV_BLOCK) && defined(BLE_CFG_SNV_NUM)
_Static_assert((BLE_CFG_SNV_ADDR) + (BLE_CFG_SNV_BLOCK) * (BLE_CFG_SNV_NUM) <= CLP_DF_CFG_OFF, "CLP CFG overlaps BLE SNV");
#endif
#if defined(OTA_DATAFLASH_ADDR)
_Static_assert((OTA_DATAFLASH_ADDR) + EEPROM_PAGE_SIZE <= CLP_DF_CFG_OFF, "CLP CFG overlaps OTA flag page");
#endif
#if defined(MESH_MODEL_STORE_BASE) && defined(MESH_MODEL_STORE_SIZE)
_Static_assert((MESH_MODEL_STORE_BASE) + (MESH_MODEL_STORE_SIZE) <= CLP_DF_CFG_OFF, "CLP CFG overlaps mesh model store");
#endif
_Static_assert(CLP_DF_CFG_OFF + CLP_DF_PAGE <= 0x8000u, "CLP CFG beyond DataFlash (32KB)");
#endif
