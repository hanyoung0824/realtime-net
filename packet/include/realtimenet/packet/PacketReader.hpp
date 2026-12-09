#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace realtimenet
{
    class PacketReader
    {
    public:
        explicit PacketReader(std::span<const std::uint8_t> data);

        bool readUInt16(std::uint16_t &out);
        bool readUInt64(std::uint64_t &out);
        bool readInt32(std::int32_t &out);
        // NaN, 무한대도 그대로 읽음. 받는 쪽 validate()에서 std::isfinite()로 걸러야 함
        bool readFloat32(float &out);
        bool readString(std::string &out);

        bool isEnd() const
        {
            return m_position == m_data.size();
        }

    private:
        std::size_t remaining() const
        {
            return m_data.size() - m_position;
        }

    private:
        std::span<const std::uint8_t> m_data;
        std::size_t m_position = 0;
    };
} // namespace realtimenet
