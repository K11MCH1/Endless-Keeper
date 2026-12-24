#pragma once
// Endless Keeper: immutable sprite payloads, published once by each loader.
// EKSD and EKSH have a compressed length but no uncompressed length.
#include "kfx_deflate.h"
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <memory>
#include <vector>
#include <zlib.h>

class SpriteArchive {
    struct Free { void operator()(uint8_t* p) const { std::free(p); } };
    std::unique_ptr<uint8_t, Free> m_body;
    size_t m_length = 0;
    std::vector<uint8_t> m_payload;
public:
    // In the optional path the final allocation also serves as the decode
    // buffer. Keep the tiny record headers and index the payloads in place.
    // If the initial estimate is too small, use the existing growing reader.
    bool Unpack(const uint8_t* src, uint32_t bytes, size_t estimate, size_t limit,
                std::vector<uint8_t>& scratch)
    {
        if (!estimate || !bytes || !src) return false;
        const char* option = std::getenv("KFX_SPRITE_ARCHIVE");
        const bool verify = option && std::strcmp(option, "2") == 0;
        if ((verify || (option && std::strcmp(option, "1") == 0)) && estimate <= limit)
        {
            m_body.reset(static_cast<uint8_t*>(std::malloc(estimate)));
            size_t actual = 0;
            if (m_body && kfx_zlib_uncompress(m_body.get(), estimate, src, bytes, &actual) && actual)
            {
                if (verify)
                {
                    scratch.resize(actual);
                    uLongf check = (uLongf)actual;
                    if (uncompress(scratch.data(), &check, src, bytes) != Z_OK ||
                        check != actual || std::memcmp(scratch.data(), m_body.get(), actual) != 0)
                        return false;
                }
                auto* original = m_body.release();
                auto* trimmed = static_cast<uint8_t*>(std::realloc(original, actual));
                m_body.reset(trimmed ? trimmed : original);
                m_length = actual;
                return true;
            }
            m_body.reset();
        }
        scratch.resize(estimate);
        for (;;)
        {
            uLongf out = (uLongf)scratch.size();
            const int result = uncompress(scratch.data(), &out, src, bytes);
            if (result == Z_OK)
            {
                scratch.resize(out);
                m_payload.reserve(out);
                return true;
            }
            if (result != Z_BUF_ERROR || scratch.size() > limit) return false;
            scratch.resize(scratch.size() * 2);
        }
    }

    // The caller checks each offset and length against the unpacked size.
    uint32_t Keep(const uint8_t* body, size_t offset, size_t bytes)
    {
        if (m_body) return (uint32_t)offset;
        const auto start = (uint32_t)m_payload.size();
        m_payload.insert(m_payload.end(), body + offset, body + offset + bytes);
        return start;
    }
    bool Indexed() const { return m_body != nullptr; }
    const uint8_t* data() const { return m_body ? m_body.get() : m_payload.data(); }
    size_t size() const { return m_body ? m_length : m_payload.size(); }
};
