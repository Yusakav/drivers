#include "clp.h"

/* ------------------------------------------------------------------ CRC */
uint16_t clp_crc16(const uint8_t *p, uint32_t n, uint16_t crc)   /* CCITT-FALSE */
{
    while (n--) {
        crc ^= (uint16_t)(*p++) << 8;
        for (int i = 0; i < 8; i++)
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

/* CRC32/IEEE(同 zlib)，半字节查表。首次传 crc=0，可分段链式调用 */
uint32_t clp_crc32(const uint8_t *p, uint32_t n, uint32_t crc)
{
    static const uint32_t t[16] = {
        0x00000000,0x1DB71064,0x3B6E20C8,0x26D930AC,0x76DC4190,0x6B6B51F4,0x4DB26158,0x5005713C,
        0xEDB88320,0xF00F9344,0xD6D6A3E8,0xCB61B38C,0x9B64C2B0,0x86D3D2D4,0xA00AE278,0xBDBDF21C };
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        crc = (crc >> 4) ^ t[crc & 0x0F];
        crc = (crc >> 4) ^ t[crc & 0x0F];
    }
    return ~crc;
}

