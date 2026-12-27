#pragma once

#include <string>

namespace ESRDS1600
{

// Takes the messages out of the bytes a web socket server sends.
class MessageReader
{
public:
	enum class Kind { None, Text, Ping, Close, Broken };

	void Feed(const char* bytes, std::size_t count) { m_Bytes.append(bytes, count); }

	// None until a whole message has come in.
	Kind Next(std::string& message);

private:
	std::string m_Bytes;
	std::string m_Parts;		// of a message sent in several frames
};

// One frame from the client, which has to be masked.
std::string MakeFrame(int opcode, const std::string& payload);

// The text value of a name in a JSON message, wherever it is. Enough for messages in which
// the names are known and the values are callsigns and the like.
std::string TextValue(const std::string& json, const std::string& name);

} // namespace ESRDS1600
