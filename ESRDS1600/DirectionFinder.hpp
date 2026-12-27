#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace ESRDS1600
{

// Learns who is transmitting from the TrackAudio voice client, which tells on a web socket on
// this computer. EuroScope itself does not know.
class DirectionFinder
{
public:
	explicit DirectionFinder(unsigned short port = 49080) : m_Port(port) {}
	~DirectionFinder() { Stop(); }
	DirectionFinder(const DirectionFinder&) = delete;
	DirectionFinder& operator=(const DirectionFinder&) = delete;

	// Listens on a thread of its own, and tries again every few seconds while there is nobody
	// to listen to.
	void Start();
	void Stop();

	bool IsConnected() const { return m_Connected; }
	std::vector<std::string> Transmitting() const;

private:
	void Run();
	void Listen();
	void Understand(const std::string& message);

	const unsigned short m_Port;
	std::thread m_Thread;
	std::atomic<bool> m_Stop{ false };
	std::atomic<bool> m_Connected{ false };
	mutable std::mutex m_Mutex;
	std::condition_variable m_Wake;
	std::set<std::string> m_Transmitting;
};

} // namespace ESRDS1600
