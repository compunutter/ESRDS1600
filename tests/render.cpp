// Draws the display to a bitmap, with traffic like that in the 2019 photograph.
//   render <sector file> <map file> <output.bmp> [width height] [option=value ...]
// Options are the names in Settings.cpp, and window, metar, arrivals (a runway), press (a button), entry, qnh, select, under, menu, open, offline, transmit, line and pointer=x,y.
#include "../ESRDS1600/Painter.hpp"
#include "../ESRDS1600/Paths.hpp"
#include "../ESRDS1600/TextLines.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>

using namespace ESRDS1600;

namespace
{

GeoPoint field = { 50.734167, -3.413889 };		// that the traffic is about: Exeter, unless the maps are of another airport

Target Make(const char* callsign, const char* squawk, double bearing, double distance, double track, int speed, int level, int rate)
{
	Target target;
	target.callsign = callsign;
	target.squawk = squawk;
	target.position = Destination(field, bearing, distance);
	target.track = track;
	target.groundSpeed = speed;
	target.flightLevel = level;
	target.verticalSpeed = rate;
	target.primary = target.secondary = target.modeC = true;
	for (int i = 1; i <= 12; ++i)
		target.history.push_back(Destination(target.position, track + 180.0, speed * 5.0 * i / 3600.0));
	return target;
}

Traffic Example()
{
	Traffic traffic = {
		Make("BAW12K", "2207", 313, 46, 80, 480, 37000, 0),
		Make("VIR26C", "4446", 311, 30, 75, 441, 31500, 1200),
		Make("DAL84", "5320", 114, 12, 60, 500, 39000, 0),
		Make("UAL27", "6014", 97, 37, 85, 510, 37000, 0),
		Make("EXS4PB", "0402", 78, 9, 256, 210, 3600, -900),
		Make("BEE52F", "0411", 180, 14, 10, 250, 6500, -1400),
		Make("RYR9FM", "0423", 25, 22, 200, 320, 11000, 0),
		Make("GBNVD", "7000", 60, 6, 140, 95, 1900, 0) };
	for (std::size_t i = 4; i < 7; ++i)
		traffic[i].correlated = true;
	traffic[4].mine = true;
	traffic[4].type = "B738";
	traffic[4].destination = "EGTE";
	traffic[4].clearedLevel = 2600;
	traffic[6].offered = true;
	traffic[6].type = "B38M";
	traffic[6].destination = "LEMG";
	traffic[6].clearedLevel = 19000;
	Target bird;
	bird.position = Destination(field, 205, 24);
	bird.primary = true;
	bird.callsign = "~1";
	traffic.push_back(bird);
	return traffic;
}

bool SaveBitmap(const char* path, int width, int height, const void* bits)
{
	BITMAPFILEHEADER file = {};
	BITMAPINFOHEADER info = {};
	info.biSize = sizeof info;
	info.biWidth = width;
	info.biHeight = -height;
	info.biPlanes = 1;
	info.biBitCount = 32;
	file.bfType = 0x4D42;
	file.bfOffBits = sizeof file + sizeof info;
	file.bfSize = file.bfOffBits + width * height * 4;
	FILE* output = std::fopen(path, "wb");
	if (output == nullptr)
		return false;
	std::fwrite(&file, sizeof file, 1, output);
	std::fwrite(&info, sizeof info, 1, output);
	std::fwrite(bits, 4, static_cast<std::size_t>(width) * height, output);
	return std::fclose(output) == 0;
}

} // namespace

int main(int count, char** arguments)
{
	if (count < 4)
		return std::puts("render <sector file> <map file> <output.bmp> [width height] [option=value ...]"), 2;
	const int width = count > 5 ? std::atoi(arguments[4]) : 1920, height = count > 5 ? std::atoi(arguments[5]) : 1080;

	const auto start = std::chrono::steady_clock::now();
	const std::shared_ptr<const SectorData> sector = LoadSector(arguments[1]);
	std::string definitions;
	ReadWholeFile(arguments[2], definitions);
	const std::shared_ptr<const MapSet> maps = BuildMapSet(definitions, sector.get());
	const auto loaded = std::chrono::steady_clock::now();
	for (const std::string& problem : maps->problems)
		std::printf("problem: %s\n", problem.c_str());

	if (maps->airfieldName != FIRST_AIRPORT)
		field = maps->airfield;

	Console console;
	console.SetMaps(maps.get());
	console.settings = console.Usual();
	SettingsWindow window;
	Frame frame;
	frame.window = &window;
	frame.status.connected = frame.status.dfConnected = true;
	frame.status.sectorFound = sector != nullptr;
	frame.status.position = "TEN";
	const GeoPoint centre = maps->radar;
	bool pointer = false;
	for (int i = 6; i < count; ++i)
	{
		const std::string option = arguments[i];
		const std::string name = option.substr(0, option.find('=')), value = option.substr(option.find('=') + 1);
		console.settings.Load(name, value);
		if (name == "qnh")
		{
			frame.status.metarQnh = std::atoi(value.c_str());
			frame.status.metarTime = "04:20";
		}
		else if (name == "offline")
			frame.status.connected = false;
		else if (name == "metar")
		{
			frame.status.wind = WindOfMetar(value);
			frame.status.weather = WeatherOfMetar(value);
		}
		else if (name == "window")
			window.open = true;
		else if (name == "arrivals")
			console.SetArrivals({ value });
		else if (name == "select")
			console.Select(value);
		else if (name == "under")
			frame.under = value;
		else if (name == "menu")
			frame.onMenu = true;
		else if (name == "open")
			console.menuOpen = true;
		else if (name == "press")
			console.Press(std::atoi(value.c_str()));
		else if (name == "entry")
			for (char key : value)
				console.PressKey(key);
		else if (name == "transmit")
			frame.transmitting.push_back(value);
		else if (name == "line")
		{
			// From one aircraft to a place 20 nm south west of the field.
			console.Press(10);
			console.Press(0);
			console.Click(MouseButton::Left, GeoPoint(), value);
			console.Click(MouseButton::Left, Destination(maps->airfield, 225, 20), "");
		}
		else if (name == "pointer")
		{
			pointer = std::sscanf(value.c_str(), "%ld,%ld", &frame.pointer.x, &frame.pointer.y) == 2;
			frame.hasPointer = pointer;
		}
	}

	const RECT area = { 0, 0, width, height };
	frame.layout = MakeLayout(area, console.settings, console.menuOpen);
	// EuroScope's projection for this sector file: 60 and 36.06 nm to a degree.
	const double scale = frame.layout.Radius() / console.settings.range;
	const POINT middle = frame.layout.Centre();
	const GeoPoint places[3] = { centre, { centre.lat + 2.0, centre.lon }, { centre.lat, centre.lon + 3.0 } };
	Point screen[3];
	for (int i = 0; i < 3; ++i)
		screen[i] = { middle.x + (places[i].lon - centre.lon) * 36.06 * scale, middle.y - (places[i].lat - centre.lat) * 60.0 * scale };
	frame.view = View(places, screen);
	const Traffic traffic = Example();
	console.SetAlerts(FindAlerts(console.settings, frame.status, maps.get(), traffic));
	frame.maps = maps.get();
	frame.console = &console;
	frame.traffic = &traffic;
	frame.time = { 2019, 9, 6, 21, 4, 38, 53, 0 };

	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof info.bmiHeader;
	info.bmiHeader.biWidth = width;
	info.bmiHeader.biHeight = -height;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	void* bits = nullptr;
	const HDC context = CreateCompatibleDC(NULL);
	const HBITMAP bitmap = CreateDIBSection(context, &info, DIB_RGB_COLORS, &bits, NULL, 0);
	const HGDIOBJ previous = SelectObject(context, bitmap);

	Painter painter;
	const auto before = std::chrono::steady_clock::now();
	painter.Paint(context, frame);
	GdiFlush();
	const auto first = std::chrono::steady_clock::now();
	for (int i = 0; i < 20; ++i)
		painter.Paint(context, frame);
	GdiFlush();
	const auto second = std::chrono::steady_clock::now();
	const auto ms = [](auto from, auto to) { return std::chrono::duration<double, std::milli>(to - from).count(); };
	std::printf("load %.0f ms, first picture %.1f ms, later ones %.1f ms, %zu hits\n", ms(start, loaded), ms(before, first),
		ms(first, second) / 20, painter.Hits().size());

	const bool saved = SaveBitmap(arguments[3], width, height, bits);
	SelectObject(context, previous);
	DeleteObject(bitmap);
	DeleteDC(context);
	return saved ? 0 : 1;
}
