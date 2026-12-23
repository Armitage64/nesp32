#pragma once
#include <stdint.h>
static inline uint32_t esp_rom_crc32_le(uint32_t c,const uint8_t*b,uint32_t n){c=~c;while(n--){c^=*b++;for(int i=0;i<8;i++)c=c&1?(c>>1)^0xEDB88320:c>>1;}return ~c;}
