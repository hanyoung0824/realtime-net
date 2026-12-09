#include "realtimenet/packet/PacketWriter.hpp"

#include "realtimenet/packet/Packet.hpp"

#include <bit>
#include <limits>

namespace realtimenet
{
    PacketWriter::PacketWriter(std::uint16_t id)
    {
        m_buffer.resize(2);
        writeUInt16(id);
    }

    void PacketWriter::writeUInt16(std::uint16_t value)
    {
        m_buffer.push_back(static_cast<std::uint8_t>(value & 0xFF));
        m_buffer.push_back(static_cast<std::uint8_t>(value >> 8));
    }

    void PacketWriter::writeUInt64(std::uint64_t value)
    {
        for (int shift = 0; shift < 64; shift += 8)
        {
            m_buffer.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFF));
        }
    }

    void PacketWriter::writeInt32(std::int32_t value)
    {
        const auto bits = static_cast<std::uint32_t>(value);

        for (int shift = 0; shift < 32; shift += 8)
        {
            m_buffer.push_back(static_cast<std::uint8_t>((bits >> shift) & 0xFF));
        }
    }

    void PacketWriter::writeFloat32(float value)
    {
        static_assert(std::numeric_limits<float>::is_iec559 && sizeof(float) == 4, "float must be IEEE 754 binary32");

        writeInt32(std::bit_cast<std::int32_t>(value));
    }

    void PacketWriter::writeString(std::string_view value)
    {
        if (value.size() > std::numeric_limits<std::uint16_t>::max())
        {
            m_failed = true;
            return;
        }

        writeUInt16(static_cast<std::uint16_t>(value.size()));
        m_buffer.insert(m_buffer.end(), value.begin(), value.end());
    }

    std::optional<std::vector<std::uint8_t>> PacketWriter::finish()
    {
        if (m_failed || m_buffer.size() > maxPacketSize)
        {
            return std::nullopt;
        }

        const auto size = static_cast<std::uint16_t>(m_buffer.size());
        m_buffer[0] = static_cast<std::uint8_t>(size & 0xFF);
        m_buffer[1] = static_cast<std::uint8_t>(size >> 8);
        return std::move(m_buffer);
    }
} // namespace realtimenet
