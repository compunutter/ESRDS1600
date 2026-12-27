// Listens like the plugin does and says who is transmitting.
//   direction_finder <port> <seconds>
// tests\fake_trackaudio.js plays the other side.
#include "../ESRDS1600/DirectionFinder.hpp"

#include <windows.h>

#include <cstdio>
#include <cstdlib>

int main(int count, char** arguments)
{
	if (count < 3)
		return std::puts("direction_finder <port> <seconds>"), 2;
	ESRDS1600::DirectionFinder finder(static_cast<unsigned short>(std::atoi(arguments[1])));
	finder.Start();
	std::string last = "?";
	const ULONGLONG end = GetTickCount64() + std::atoi(arguments[2]) * 1000ull;
	while (GetTickCount64() < end)
	{
		std::string now = finder.IsConnected() ? "connected:" : "not connected";
		for (const std::string& callsign : finder.Transmitting())
			now += " " + callsign;
		if (now != last)
			std::puts(now.c_str());
		last = now;
		Sleep(20);
	}
	const ULONGLONG before = GetTickCount64();
	finder.Stop();
	std::printf("stopped in %s\n", GetTickCount64() - before < 400 ? "time" : "TOO LONG");
	return 0;
}
