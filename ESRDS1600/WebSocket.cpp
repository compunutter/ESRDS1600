#include "WebSocket.hpp"

#include <cstdint>

namespace ESRDS1600
{
namespace
{

const std::uint64_t LONGEST = 1 << 20;

} // namespace

MessageReader::Kind MessageReader::Next(std::string& message)
{
	for (;;)
	{
		const auto byte = [&](std::size_t at) { return static_cast<unsigned char>(m_Bytes[at]); };
		if (m_Bytes.size() < 2)
			return Kind::None;
		const bool last = (byte(0) & 0x80) != 0;
		const int opcode = byte(0) & 0x0F;
		if ((byte(1) & 0x80) != 0)
			return Kind::Broken;		// a server does not mask
		std::uint64_t length = byte(1) & 0x7F;
		const std::size_t extra = length == 126 ? 2 : length == 127 ? 8 : 0;
		if (m_Bytes.size() < 2 + extra)
			return Kind::None;
		if (extra > 0)
			length = 0;
		for (std::size_t i = 0; i < extra; ++i)
			length = length << 8 | byte(2 + i);
		if (length > LONGEST || m_Parts.size() > LONGEST)
			return Kind::Broken;
		const std::size_t begin = 2 + extra, size = static_cast<std::size_t>(length);
		if (m_Bytes.size() < begin + size)
			return Kind::None;
		const std::string payload = m_Bytes.substr(begin, size);
		m_Bytes.erase(0, begin + size);

		switch (opcode)
		{
		case 0x8: return Kind::Close;
		case 0x9: message = payload; return Kind::Ping;
		case 0xA: break;
		case 0x0: case 0x1: case 0x2:
			m_Parts += payload;
			if (!last)
				break;
			message.swap(m_Parts);
			m_Parts.clear();
			return Kind::Text;
		default: return Kind::Broken;
		}
	}
}

std::string MakeFrame(int opcode, const std::string& payload)
{
	// Only ever used to answer a ping, which is at most 125 bytes.
	const std::string body = payload.substr(0, 125);
	const char mask[4] = { 0x12, 0x34, 0x56, 0x78 };
	std::string frame;
	frame += static_cast<char>(0x80 | opcode);
	frame += static_cast<char>(0x80 | body.size());
	frame.append(mask, 4);
	for (std::size_t i = 0; i < body.size(); ++i)
		frame += static_cast<char>(body[i] ^ mask[i % 4]);
	return frame;
}

std::string TextValue(const std::string& json, const std::string& name)
{
	const std::string quoted = "\"" + name + "\"";
	for (std::size_t at = json.find(quoted); at != std::string::npos; at = json.find(quoted, at + 1))
	{
		std::size_t next = json.find_first_not_of(" \t\r\n", at + quoted.size());
		if (next == std::string::npos || json[next] != ':')
			continue;
		next = json.find_first_not_of(" \t\r\n", next + 1);
		if (next == std::string::npos || json[next] != '"')
			continue;
		const std::size_t end = json.find('"', next + 1);
		return end == std::string::npos ? std::string() : json.substr(next + 1, end - next - 1);
	}
	return std::string();
}

} // namespace ESRDS1600
