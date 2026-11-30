#pragma once
#include <cstdint>
#include <span>
namespace mapper::input::protocols::wire {
inline std::uint16_t u16(const std::uint8_t* p) noexcept {return std::uint16_t(p[0])|(std::uint16_t(p[1])<<8);}
inline std::int16_t i16(const std::uint8_t* p) noexcept {return static_cast<std::int16_t>(u16(p));}
inline std::uint32_t u32(const std::uint8_t* p) noexcept {return std::uint32_t(u16(p))|(std::uint32_t(u16(p+2))<<16);}
// IEEE CRC-32, as SDL_crc32 uses. HIDP input header 0xA1 participates in BT CRC.
inline std::uint32_t crc32(std::span<const std::uint8_t> bytes,std::uint32_t previous=0) noexcept {
    auto crc=~previous;
    for(auto b:bytes){crc^=b;for(unsigned i=0;i<8;++i)crc=(crc>>1)^((crc&1)?0xedb88320u:0u);}
    return ~crc;
}
}
