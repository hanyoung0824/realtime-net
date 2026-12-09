#include "realtimenet/packet/PacketReader.hpp"

#include <bit>
#include <limits>

namespace realtimenet
{
    PacketReader::PacketReader(std::span<const std::uint8_t> data) : m_data(data) {}

    bool PacketReader::readUInt16(std::uint16_t &out)
    {
        if (remaining() < 2)
        {
            return false;
        }

        out = static_cast<std::uint16_t>(m_data[m_position] | (m_data[m_position + 1] << 8));
        m_position += 2;
        return true;
    }

    bool PacketReader::readUInt64(std::uint64_t &out)
    {
        if (remaining() < 8)
        {
            return false;
        }

        out = 0;

        for (int i = 7; i >= 0; --i)
        {
            out = out << 8 | m_data[m_position + i];
        }

        m_position += 8;
        return true;
    }

    bool PacketReader::readInt32(std::int32_t &out)
    {
        if (remaining() < 4)
        {
            return false;
        }

        std::uint32_t bits = 0;

        for (int i = 3; i >= 0; --i)
        {
            bits = bits << 8 | m_data[m_position + i];
        }

        out = static_cast<std::int32_t>(bits);
        m_position += 4;
        return true;
    }

    bool PacketReader::readFloat32(float &out)
    {
        static_assert(std::numeric_limits<float>::is_iec559 && sizeof(float) == 4, "float must be IEEE 754 binary32");

        std::int32_t bits = 0;

        if (!readInt32(bits))
        {
            return false;
        }

        out = std::bit_cast<float>(bits);
        return true;
    }

    bool PacketReader::readString(std::string &out)
    {
        std::uint16_t length = 0;

        if (!readUInt16(length) || remaining() < length)
        {
            return false;
        }

        const auto begin = m_data.begin() + m_position;
        out.assign(begin, begin + length);
        m_position += length;
        return true;
    }
} // namespace realtimenet
