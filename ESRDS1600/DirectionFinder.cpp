// Before windows.h, which would bring in the old version of it.
#include <winsock2.h>

#include "DirectionFinder.hpp"

#include "WebSocket.hpp"

#include <chrono>

namespace ESRDS1600
{
namespace
{

const int PATIENCE_MS = 200;		// between looks at whether to stop
const int RETRY_SECONDS = 5;

class Socket
{
public:
	Socket() : m_Handle(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)) {}
	~Socket()
	{
		if (m_Handle != INVALID_SOCKET)
			closesocket(m_Handle);
	}
	Socket(const Socket&) = delete;
	Socket& operator=(const Socket&) = delete;

	// Only ever to this computer. Windows takes a second or two to find that nobody is there,
	// so this looks at whether to stop meanwhile.
	bool Connect(unsigned short port, const std::atomic<bool>& stop)
	{
		u_long nonBlocking = 1;
		if (m_Handle == INVALID_SOCKET || ioctlsocket(m_Handle, FIONBIO, &nonBlocking) != 0)
			return false;
		sockaddr_in address = {};
		address.sin_family = AF_INET;
		address.sin_port = htons(port);
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		if (connect(m_Handle, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0)
			return true;
		if (WSAGetLastError() != WSAEWOULDBLOCK)
			return false;
		for (int waited = 0; waited < 3000 && !stop; waited += PATIENCE_MS)
		{
			fd_set writable, failed;
			FD_ZERO(&writable);
			FD_ZERO(&failed);
			FD_SET(m_Handle, &writable);
			FD_SET(m_Handle, &failed);
			const timeval wait = { 0, PATIENCE_MS * 1000 };
			if (select(0, NULL, &writable, &failed, &wait) != 0)
				return FD_ISSET(m_Handle, &writable) != 0;
		}
		return false;
	}

	// All of these messages are a few hundred bytes at most, so they always go in one piece.
	bool Send(const std::string& bytes)
	{
		return send(m_Handle, bytes.data(), static_cast<int>(bytes.size()), 0) == static_cast<int>(bytes.size());
	}

	// The number of bytes, 0 when nothing came in time, or -1 when the other side is gone.
	int Receive(char* buffer, int size)
	{
		fd_set readable;
		FD_ZERO(&readable);
		FD_SET(m_Handle, &readable);
		const timeval wait = { 0, PATIENCE_MS * 1000 };
		const int ready = select(0, &readable, NULL, NULL, &wait);
		if (ready == 0)
			return 0;
		const int count = ready < 0 ? -1 : recv(m_Handle, buffer, size, 0);
		return count > 0 ? count : -1;
	}

private:
	SOCKET m_Handle;
};

} // namespace

void DirectionFinder::Start()
{
	if (m_Thread.joinable())
		return;
	m_Stop = false;
	m_Thread = std::thread(&DirectionFinder::Run, this);
}

void DirectionFinder::Stop()
{
	{
		const std::lock_guard<std::mutex> lock(m_Mutex);
		m_Stop = true;
	}
	m_Wake.notify_all();
	if (m_Thread.joinable())
		m_Thread.join();
}

std::vector<std::string> DirectionFinder::Transmitting() const
{
	const std::lock_guard<std::mutex> lock(m_Mutex);
	return std::vector<std::string>(m_Transmitting.begin(), m_Transmitting.end());
}

void DirectionFinder::Run()
{
	WSADATA data;
	if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
		return;
	while (!m_Stop)
	{
		Listen();
		m_Connected = false;
		std::unique_lock<std::mutex> lock(m_Mutex);
		m_Transmitting.clear();
		m_Wake.wait_for(lock, std::chrono::seconds(RETRY_SECONDS), [this] { return m_Stop.load(); });
	}
	WSACleanup();
}

void DirectionFinder::Listen()
{
	Socket connection;
	if (!connection.Connect(m_Port, m_Stop) || !connection.Send("GET /ws HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(m_Port)
		+ "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: RVNFeGV0ZXJSYWRhckRGMQ==\r\nSec-WebSocket-Version: 13\r\n\r\n"))
		return;

	std::string answer;
	MessageReader reader;
	char buffer[4096];
	const auto start = std::chrono::steady_clock::now();
	while (!m_Stop)
	{
		const int count = connection.Receive(buffer, sizeof buffer);
		if (count < 0)
			return;
		if (!m_Connected)
		{
			answer.append(buffer, count);
			const std::size_t end = answer.find("\r\n\r\n");
			if (end == std::string::npos)
			{
				if (answer.size() > 16384 || std::chrono::steady_clock::now() - start > std::chrono::seconds(5))
					return;
				continue;
			}
			if (answer.compare(0, 12, "HTTP/1.1 101") != 0)
				return;
			m_Connected = true;
			reader.Feed(answer.data() + end + 4, answer.size() - end - 4);
		}
		else
			reader.Feed(buffer, count);

		std::string message;
		for (MessageReader::Kind kind = reader.Next(message); kind != MessageReader::Kind::None; kind = reader.Next(message))
		{
			if (kind == MessageReader::Kind::Text)
				Understand(message);
			else if (kind != MessageReader::Kind::Ping || !connection.Send(MakeFrame(0xA, message)))
				return;
		}
	}
}

void DirectionFinder::Understand(const std::string& message)
{
	const std::string type = TextValue(message, "type");
	if (type != "kRxBegin" && type != "kRxEnd")
		return;
	const std::string callsign = TextValue(message, "callsign");
	if (callsign.empty())
		return;
	const std::lock_guard<std::mutex> lock(m_Mutex);
	if (type == "kRxBegin")
		m_Transmitting.insert(callsign);
	else
		m_Transmitting.erase(callsign);
}

} // namespace ESRDS1600
