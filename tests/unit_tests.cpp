// Checks the parts that need no EuroScope. Give it a sector file to check the real map as well.
#include "../ESRDS1600/Airports.hpp"
#include "../ESRDS1600/Alerts.hpp"
#include "../ESRDS1600/Console.hpp"
#include "../ESRDS1600/CrossCursor.hpp"
#include "../ESRDS1600/Geo.hpp"
#include "../ESRDS1600/Label.hpp"
#include "../ESRDS1600/Layout.hpp"
#include "../ESRDS1600/MapEdit.hpp"
#include "../ESRDS1600/MapSet.hpp"
#include "../ESRDS1600/Metar.hpp"
#include "../ESRDS1600/Painter.hpp"
#include "../ESRDS1600/Paths.hpp"
#include "../ESRDS1600/Sector.hpp"
#include "../ESRDS1600/SettingsWindow.hpp"
#include "../ESRDS1600/Updates.hpp"
#include "../ESRDS1600/View.hpp"
#include "../ESRDS1600/WebSocket.hpp"
#include "../ESRDS1600/Instruments.hpp"

#include <cstdio>
#include <fstream>
#include <functional>
#include <random>

using namespace ESRDS1600;

static int g_Failed = 0, g_Checked = 0;

#define CHECK(condition) \
	do { ++g_Checked; if (!(condition)) { ++g_Failed; std::printf("FAILED line %d: %s\n", __LINE__, #condition); } } while (false)

static bool Near(double left, double right, double tolerance) { return std::fabs(left - right) <= tolerance; }

static const GeoPoint EXETER = { 50.734167, -3.413889 };

static void TestGeo()
{
	// What the real display shows for this position: 75.7nm 059/240, with 1 degree west. It
	// measures from the radar head.
	const GeoPoint head = { 50.730280, -3.417222 }, cursor = { 51.0 + 23.24 / 60.0, -(1.0 + 42.68 / 60.0) };
	CHECK(Near(DistanceNm(head, cursor), 75.7, 0.1));
	CHECK(std::lround(Bearing(head, cursor) + 1.0) == 59);
	CHECK(std::lround(Bearing(cursor, head) + 1.0) == 240);

	const GeoPoint there = Destination(EXETER, 123.0, 40.0);
	CHECK(Near(DistanceNm(EXETER, there), 40.0, 1e-6));
	CHECK(Near(Bearing(EXETER, there), 123.0, 1e-6));
	CHECK(Near(WholeTurn(-1.0), 359.0, 1e-9));
	CHECK(Near(WholeTurn(720.0), 0.0, 1e-9));
}

static void TestView()
{
	const GeoPoint places[3] = { EXETER, { 52.7, -3.4 }, { 50.7, 0.6 } };
	Point screen[3];
	for (int i = 0; i < 3; ++i)
		screen[i] = { 500.0 + (places[i].lon - EXETER.lon) * 360.6, 400.0 - (places[i].lat - EXETER.lat) * 600.0 };
	const View view(places, screen);
	CHECK(view.IsValid());
	const Point middle = view.ToScreen(EXETER);
	CHECK(Near(middle.x, 500.0, 1e-6) && Near(middle.y, 400.0, 1e-6));
	const GeoPoint back = view.ToPlace(view.ToScreen({ 51.2, -2.9 }));
	CHECK(Near(back.lat, 51.2, 1e-9) && Near(back.lon, -2.9, 1e-9));
	CHECK(!View().IsValid());

	// The inset is true to scale in every direction.
	const View inset(EXETER, { 100.0, 100.0 }, 10.0);
	for (int bearing = 0; bearing < 360; bearing += 45)
	{
		const Point edge = inset.ToScreen(Destination(EXETER, bearing, 8.0));
		CHECK(Near(std::hypot(edge.x - 100.0, edge.y - 100.0), 80.0, 0.3));
	}
}

static void TestLayout()
{
	// Three equal squares, on a wide screen and on a tall one, and the menu fills the last.
	for (const RECT& screen : { RECT{ 0, 0, 2560, 1600 }, RECT{ 0, 0, 3440, 1333 }, RECT{ 0, 0, 1600, 1200 }, RECT{ 0, 0, 1200, 1600 } })
	{
		const Layout layout = MakeLayout(screen);
		const int side = std::min(WidthOf(screen), HeightOf(screen)) / 3;
		for (const RECT& square : { layout.inset, layout.menu, RECT{ layout.status.left, layout.status.top, layout.prompt.right, layout.prompt.bottom } })
			CHECK(std::abs(WidthOf(square) - side) <= 1 && std::abs(HeightOf(square) - side) <= 1);
		RECT grid = {};
		for (const RECT& cell : layout.cells)
			UnionRect(&grid, &grid, &cell);
		CHECK(EqualRect(&grid, &layout.menu));
	}
	const RECT screens[] = { { 0, 30, 1920, 1080 }, { 5, 0, 1005, 1500 }, { 0, 0, 640, 480 }, { 0, 0, 2560, 1600 }, { 0, 0, 700, 700 } };
	for (const RECT& screen : screens)
	for (int choice = 0; choice < 6; ++choice)
	{
		Settings settings;
		settings.panelText = choice / 2 == 0 ? 100 : choice / 2 == 1 ? SMALLEST_PANEL_TEXT : LARGEST_PANEL_TEXT;
		settings.monitor = choice % 2 == 1;
		const Layout layout = MakeLayout(screen, settings);
		CHECK(layout.tall == (HeightOf(screen) > WidthOf(screen)));
		RECT inside;
		CHECK(EqualRect(&layout.screen, &screen) && IntersectRect(&inside, &layout.area, &screen) && EqualRect(&inside, &layout.area));
		CHECK(settings.monitor || EqualRect(&layout.area, &screen));
		std::vector<RECT> parts = { layout.inset, layout.status, layout.message, layout.prompt, layout.menu };
		// The filter page, from top to bottom and from left to right, all of it inside.
		for (int row = 0; row < FILTER_ROWS; ++row)
			for (int column = 0; column < FILTER_COLUMNS; ++column)
			{
				const RECT cell = layout.FilterCell(row, column);
				RECT all;
				UnionRect(&all, &cell, &layout.inset);
				CHECK(EqualRect(&all, &layout.inset) && !IsRectEmpty(&cell));
				CHECK(row == 0 || layout.FilterCell(row - 1, column).bottom == cell.top);
				CHECK(column == 0 || layout.FilterCell(row, column - 1).right == cell.left);
			}
		for (const RECT& part : parts)
		{
			RECT all;
			UnionRect(&all, &part, &layout.panel);
			CHECK(EqualRect(&all, &layout.panel));
			CHECK(WidthOf(part) > 0 && HeightOf(part) > 0);
		}
		for (std::size_t i = 0; i < parts.size(); ++i)
			for (std::size_t j = i + 1; j < parts.size(); ++j)
			{
				RECT overlap;
				CHECK(!IntersectRect(&overlap, &parts[i], &parts[j]));
			}
		RECT overlap;
		CHECK(!IntersectRect(&overlap, &layout.clear, &layout.accept));
		CHECK(!IntersectRect(&overlap, &layout.clear, &layout.keys[2]));
	}

	// Larger and smaller text, on the user's screen and on a tall one.
	for (const RECT& screen : { RECT{ 0, 0, 3440, 1333 }, RECT{ 0, 0, 1920, 1000 }, RECT{ 0, 0, 1000, 1500 } })
	{
		Settings settings;
		const Layout usual = MakeLayout(screen, settings);
		for (int percent : { 70, 90, 110, 140 })
		{
			settings.panelText = percent;
			const Layout layout = MakeLayout(screen, settings);
			CHECK(std::abs(layout.text - usual.text * percent / 100.0) <= 1.0);
			CHECK(HeightOf(layout.status) >= layout.text * 10 && WidthOf(layout.status) >= layout.text * 18);
			CHECK(usual.tall || EqualRect(&layout.menu, &usual.menu) || percent > 100);
		}
	}

	// The shape of the monitor in the photographs, in the middle of a wider one.
	Settings settings;
	settings.monitor = true;
	const Layout narrow = MakeLayout({ 0, 0, 3440, 1333 }, settings), wide = MakeLayout({ 0, 0, 3440, 1333 });
	CHECK(WidthOf(narrow.area) == 2133 && HeightOf(narrow.area) == 1333 && narrow.area.left == 653);
	CHECK(narrow.Radius() == wide.Radius() && narrow.Centre().y == wide.Centre().y);
	// Its centre is in the middle of what the panel leaves, and that of the whole screen in its own middle.
	CHECK(wide.Centre().x == 1720);
	for (int percent : { SMALLEST_PANEL_TEXT, 80, 100, LARGEST_PANEL_TEXT })
	{
		settings.panelText = percent;
		const Layout layout = MakeLayout({ 0, 0, 3440, 1333 }, settings);
		CHECK(std::abs((layout.Centre().x - layout.panel.right) - (layout.area.right - layout.Centre().x)) <= 1);
		CHECK(layout.Radius() == wide.Radius() && layout.Centre().x - layout.Radius() >= layout.panel.right);
	}
	settings.panelText = 100;
	const Layout low = MakeLayout({ 0, 0, 1000, 900 }, settings);
	CHECK(WidthOf(low.area) == 1000 && HeightOf(low.area) == 625 && low.area.top == 137);

	// The chat takes room from the panel, and makes its text smaller. The text on the map stays as it is.
	for (const RECT& screen : { RECT{ 0, 28, 2559, 1400 }, RECT{ 0, 28, 3439, 1340 }, RECT{ 0, 28, 1199, 1800 } })
		for (const PanelPlace panel : { PanelPlace::Left, PanelPlace::Right, PanelPlace::Box })
			for (const bool monitor : { false, true })
			{
				settings.panel = panel;
				settings.monitor = monitor;
				const Layout closed = MakeLayout(screen, settings), same = MakeLayoutAbove(screen.bottom, screen, settings, false);
				CHECK(closed.textHeight == HeightOf(closed.map) && EqualRect(&same.map, &closed.map) && same.textHeight == closed.textHeight);
				for (LONG chat : { screen.bottom - 20, screen.bottom - 150, screen.bottom - 400 })
				{
					RECT above = screen;
					above.bottom = chat;
					const Layout open = MakeLayoutAbove(chat, screen, settings, false), usual = MakeLayout(above, settings);
					CHECK(open.textHeight == closed.textHeight && open.text == usual.text && EqualRect(&open.map, &usual.map) && EqualRect(&open.panel, &usual.panel));
				}
			}
}

static void TestSettingsWindow()
{
	Settings settings;
	SettingsWindow window;
	const std::vector<SettingsWindow::Row> rows = SettingsWindow::Rows(settings);
	const auto row = [&](const char* name)
	{
		std::size_t at = 0;
		while (at < rows.size() && rows[at].name != name)
			++at;
		CHECK(at < rows.size());
		return at;
	};
	const auto value = [&](const char* name) { return SettingsWindow::Rows(settings)[row(name)].value; };

	const RECT screens[] = { { 0, 30, 1920, 1080 }, { 0, 0, 3440, 1333 }, { 5, 0, 1005, 1500 }, { 0, 0, 640, 480 }, { 0, 0, 3840, 2160 } };
	for (const RECT& screen : screens)
	{
		const SettingsWindow::Place place = window.PlaceOn(screen);
		CHECK(place.rows.size() == rows.size());
		std::vector<RECT> parts = { place.title, place.reset, place.close };
		for (const SettingsWindow::RowPlace& at : place.rows)
			parts.insert(parts.end(), { at.name, at.less, at.value, at.more });
		RECT common;
		CHECK(IntersectRect(&common, &place.whole, &screen) && EqualRect(&common, &place.whole));
		for (std::size_t i = 0; i < parts.size(); ++i)
		{
			CHECK(IntersectRect(&common, &parts[i], &place.whole) && EqualRect(&common, &parts[i]));
			for (std::size_t j = i + 1; j < parts.size(); ++j)
				CHECK(!IntersectRect(&common, &parts[i], &parts[j]));
		}
	}

	// Pressing the buttons where they are drawn.
	const RECT screen = screens[1];
	const auto press = [&](const RECT& area) { window.Click(screen, { (area.left + area.right) / 2, (area.top + area.bottom) / 2 }, settings); };
	window.open = true;
	const std::size_t panel = row("Panel text"), label = row("Label text"), font = row("Font");
	press(window.PlaceOn(screen).rows[panel].more);
	CHECK(settings.panelText == 110 && value("Panel text") == "110%" && settings.mapText == 100 && settings.labelText == 100);
	for (int i = 0; i < 9; ++i)
		press(window.PlaceOn(screen).rows[panel].more);
	CHECK(settings.panelText == LARGEST_PANEL_TEXT && !SettingsWindow::Rows(settings)[panel].more && SettingsWindow::Rows(settings)[panel].less);
	for (int i = 0; i < 9; ++i)
		press(window.PlaceOn(screen).rows[label].less);
	CHECK(settings.labelText == SMALLEST_TEXT && !SettingsWindow::Rows(settings)[label].less);
	press(window.PlaceOn(screen).rows[font].less);
	CHECK(value("Font") == FONTS[FONT_CHOICES - 1]);
	press(window.PlaceOn(screen).rows[font].more);
	CHECK(value("Font") == "Arial");
	for (const char* name : { "Text edges", "Cursor", "Clutter", "Screen", "Wind", "Pressure", "RVR" })
	{
		const std::string before = value(name);
		press(window.PlaceOn(screen).rows[row(name)].more);
		CHECK(value(name) != before);
	}
	CHECK(settings.smooth && settings.cross && settings.clutter && settings.monitor && settings.wind && settings.pressure && settings.rvr);
	for (int i = 0; i < 20; ++i)
		press(window.PlaceOn(screen).rows[row("Weather size")].more);
	CHECK(settings.windSize == LARGEST_INSTRUMENT);
	for (int i = 0; i < INSTRUMENT_COUNT; ++i)
		MoveInstrument(static_cast<Instrument>(i), screen, { 300, 200 + 40 * i }, settings);
	press(window.PlaceOn(screen).title);
	press(window.PlaceOn(screen).rows[panel].value);
	CHECK(settings.panelText == LARGEST_PANEL_TEXT);

	// Everything goes with the view.
	Settings loaded;
	for (const auto& saved : settings.Save())
		loaded.Load(saved.first, saved.second);
	CHECK(loaded.Save() == settings.Save() && loaded.panelText == LARGEST_PANEL_TEXT && loaded.monitor && loaded.windX > 0.1 && loaded.windX < 0.9 && loaded.rvrY > loaded.pressureY && loaded.pressureY > loaded.windY);
	loaded.Load("Font", "99");
	loaded.Load("MapText", "3");
	CHECK(loaded.font == FONT_CHOICES - 1 && loaded.mapText == SMALLEST_TEXT);

	// Reset is for the looks alone.
	settings.map = 2;
	settings.df = true;
	press(window.PlaceOn(screen).reset);
	Settings looks;
	looks.map = 2;
	looks.df = true;
	CHECK(settings.Save() == looks.Save());

	// It cannot be lost beyond an edge, and comes back at once when it is dragged the other way.
	window.MoveTo(screen, { -900, 5000 });
	const RECT corner = window.PlaceOn(screen).whole;
	CHECK(corner.left == screen.left && corner.bottom == screen.bottom);
	window.MoveTo(screen, { corner.left + 40, corner.top - 30 });
	CHECK(window.PlaceOn(screen).whole.left == 40 && window.PlaceOn(screen).whole.top == corner.top - 30);
	CHECK(window.Covers(screen, { 60, corner.top }) && !window.Covers(screen, { 1700, 10 }));
	press(window.PlaceOn(screen).close);
	CHECK(!window.open && !window.Covers(screen, { 60, corner.top }));
}

static void TestCursor()
{
	const HCURSOR cross = MakeCross(29, RGB(116, 124, 222));
	ICONINFO info = {};
	CHECK(cross != NULL && GetIconInfo(cross, &info) && !info.fIcon && info.xHotspot == 14 && info.yHotspot == 14);
	DeleteObject(info.hbmColor);
	DeleteObject(info.hbmMask);
	DestroyCursor(cross);

	// A window around wherever the mouse is. It is never shown.
	POINT mouse = {};
	GetCursorPos(&mouse);
	const HWND window = CreateWindowA("STATIC", "", WS_POPUP, mouse.x - 3000, mouse.y - 3000, 6000, 6000, NULL, NULL, NULL, NULL);
	CHECK(window != NULL);
	const auto ask = [&] { return SendMessageA(window, WM_SETCURSOR, reinterpret_cast<WPARAM>(window), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE)); };
	SetCursor(LoadCursor(NULL, IDC_ARROW));
	const HCURSOR arrow = GetCursor();
	{
		CrossCursor cursor;
		const RECT all = { 0, 0, 6000, 6000 }, none = { 0, 0, 10, 10 };
		cursor.Show(window, none, 29, RGB(1, 2, 3));
		ask();
		CHECK(GetCursor() == arrow);
		cursor.Show(window, all, 29, RGB(1, 2, 3));
		CHECK(ask() == TRUE && GetCursor() != arrow);
		cursor.Release();
		ask();
		CHECK(GetCursor() == arrow);
		cursor.Show(window, all, 31, RGB(1, 2, 3));
		CHECK(ask() == TRUE && GetCursor() != arrow);
		// The window goes first.
		DestroyWindow(window);
		CHECK(GetCursor() == arrow);
		cursor.Release();
	}
}

static const char* const DEFINITIONS =
	"; a comment\n"
	"COLOUR:green:0:255:0\n"
	"RADAR:50.73:-3.41:60\n"
	"AIRFIELD:EGTE\n"
	"LAYER:coast\n"
	"LINES:GEO:Coast:green:SOLID:1\n"
	"LINES:AIRSPACE:EGD0*:green:DOT:2\n"
	"LAYER:other\n"
	"CENTRELINE:EGTE:10:green\n"
	"FIX:EXMOR:green:FILLED:BOLD:ABOVE\n"
	"FIX:GONE:green:OPEN:PLAIN\n"
	"MARK:TOWN:50.9:-3.4:T:green\n"
	"TEXTS:EGTE VRPs:VRP:green\n"
	"NONSENSE:1\n"
	"MAP:1:FIRST:coast\n"
	"MAP:2:SECOND ONE:coast,other,missing\n";

// The first area has four corners, the second is not in the sector file.
static const char* const AREAS =
	"COLOUR:red:255:0:0\nRADAR:50.73:-3.41:60\nAIRFIELD:EGTE\nLAYER:areas\n"
	"PATH:red:SOLID:3:51.0,-3.5:51.1,-3.4:51.0,-3.3\nPATH:red:DASH:1:51.0,-3.5:51.0\n"
	"AREA:AIRSPACE:EGD200:red:D200\nAREA:AIRSPACE:EGD201:red:D201\n"
	"LAYER:none\nMAP:1:WITH:areas\nMAP:2:WITHOUT:none\n";

static const char* const SECTOR =
	"[INFO]\r\nTest\r\nX\r\nEGTE\r\nN050.44.03.000\r\nW003.24.50.000\r\n60\r\n36.06\r\n1.5\r\n10\r\n"
	"[GEO]\r\n"
	"Coast N050.30.00.000 W003.30.00.000 N050.31.00.000 W003.30.00.000 coast\r\n"
	"      N050.31.00.000 W003.30.00.000 N050.32.00.000 W003.31.00.000 coast\r\n"
	"      N058.31.00.000 W003.30.00.000 N058.32.00.000 W003.31.00.000 coast\r\n"
	"[ARTCC]\r\n"
	"EGD012 EXMOR EXMOR N050.32.00.000 W003.31.00.000\r\n"
	"EGD100 N050.31.00.000 W003.30.00.000 N050.32.00.000 W003.31.00.000\r\n"
	"EGD200 N050.31.00.000 W003.30.00.000 N050.32.00.000 W003.30.00.000\r\n"
	"EGD200 N050.32.00.000 W003.30.00.000 N050.32.00.000 W003.31.00.000\r\n"
	"EGD200 N050.32.00.000 W003.31.00.000 N050.31.00.000 W003.31.00.000\r\n"
	"EGD200 N050.31.00.000 W003.31.00.000 N050.31.00.000 W003.30.00.000\r\n"
	"[AIRPORT]\r\nEGTE 119.805 N050.44.03.000 W003.24.50.000 D\r\n"
	"[RUNWAY]\r\n08  26  076 256 N050.43.55.430 W003.25.40.820 N050.44.11.240 W003.23.59.980 EGTE Exeter\r\n"
	"[FIXES]\r\nEXMOR N051.10.10.000 W003.21.30.000 ; a comment\r\n";

static void TestMaps(const std::string& folder)
{
	const std::string path = folder + "\\test.sct";
	std::ofstream(path, std::ios::binary) << SECTOR;
	std::ofstream(folder + "\\test.ese", std::ios::binary) << "[FREETEXT]\r\nN050.46.54.000:W002.59.54.000:EGTE VRPs:*Axminster\r\n"
		"N050.57.39.240:W003.07.04.800:Airspace Bases - Conditional Berryhead CTA:FL105*\r\n"
		"N050.34.15.960:W003.28.03.360:Airspace Bases:FL65\r\nN051.08.10.320:W003.22.30.720:EGFF Airspace Bases:4500'\r\n"
		"N057.00.00.000:W003.00.00.000:Airspace Bases:FL195\r\nN050.34.15.960:W003.28.03.360:EGTE SMAA Bases:'22\r\n[RADAR]\r\n";
	const std::shared_ptr<const SectorData> sector = LoadSector(path);
	CHECK(sector != nullptr);
	if (sector == nullptr)
		return;
	CHECK(Near(sector->variation, 1.5, 1e-9));
	CHECK(sector->points.count("EXMOR") == 1);

	const std::shared_ptr<const MapSet> maps = BuildMapSet(DEFINITIONS, sector.get());
	CHECK(maps->ColorOf("green") == RGB(0, 255, 0));
	CHECK(Near(maps->airfield.lat, 50.734167, 1e-5));
	CHECK(maps->runways.size() == 1);
	CHECK(maps->layers.size() == 2);
	// Two joined segments make one line. Scotland is left out. The danger area names a fix that
	// comes later in the file, and EGD100 does not match.
	CHECK(maps->layers[0].lines.size() == 2);
	CHECK(maps->layers[0].lines[0].points.size() == 3);
	CHECK(maps->layers[0].lines[1].style == LineStyle::Dot);
	// Each end of the runway: the line itself and ten ticks.
	CHECK(maps->layers[1].lines.size() == 22);
	const GeoPoint end = maps->layers[1].lines[11].points[1];
	CHECK(Near(DistanceNm(maps->runways[0].threshold[1], end), 10.0, 1e-3));
	CHECK(DistanceNm(maps->runways[0].threshold[0], end) > 10.5);
	CHECK(maps->layers[1].marks.size() == 3);
	CHECK(maps->layers[1].marks[0].symbol == Symbol::FilledFix && maps->layers[1].marks[0].style == TextStyle::Bold
		&& maps->layers[1].marks[0].side == TextSide::Above);
	CHECK(maps->layers[1].marks[2].text == "A");
	CHECK(maps->problems.size() == 3);		// GONE, NONSENSE and the missing layer
	CHECK(maps->Find(2) != nullptr && maps->Find(2)->layers.size() == 2);
	CHECK(maps->Find(3) == nullptr);

	// Free text as a whole, by all or a part of the name of its group, and none from far away.
	const auto texts = [&](const std::string& group, const char* style = "PLAIN")
	{
		const std::shared_ptr<const MapSet> made = BuildMapSet("COLOUR:c:1:2:3\nAIRFIELD:EGTE\nLAYER:bases\nTEXTS:" + group + ":" + style + ":c\n", sector.get());
		std::vector<std::string> all;
		for (const MapMark& mark : made->layers[0].marks)
		{
			CHECK(mark.color == RGB(1, 2, 3) && (mark.symbol == Symbol::None) == (std::string(style) != "VRP"));
			CHECK((mark.style == TextStyle::Bold) == (std::string(style) == "BOLD"));
			all.push_back(mark.text);
		}
		std::sort(all.begin(), all.end());
		CHECK(made->problems.size() == (all.empty() ? 1u : 0u));
		return all;
	};
	typedef std::vector<std::string> Texts;
	CHECK(texts("*Airspace Bases*") == Texts({ "4500'", "FL105*", "FL65" }) && texts("*Airspace Bases*", "BOLD").size() == 3);
	CHECK(texts("Airspace Bases*") == Texts({ "FL105*", "FL65" }) && texts("*Airspace Bases") == Texts({ "4500'", "FL65" }));
	CHECK(texts("Airspace Bases") == Texts({ "FL65" }) && texts("EGTE VRPs") == Texts({ "*Axminster" }) && texts("EGTE VRPs", "VRP") == Texts({ "A" }));
	CHECK(texts("space Bases").empty() && texts("Airspace Bases -").empty() && texts("Nothing*").empty());

	// Without a sector file there is still something to look at, and no list of complaints
	// about every fix.
	const std::shared_ptr<const MapSet> bare = BuildMapSet(DEFINITIONS, nullptr);
	CHECK(bare->layers[1].marks.size() == 1);
	CHECK(bare->problems.size() == 2);
	CHECK(Near(bare->airfield.lat, 50.73, 1e-9));
	CHECK(BuildMapSet("", nullptr)->maps.empty());

	const std::shared_ptr<const MapSet> areas = BuildMapSet(AREAS, sector.get());
	CHECK(areas->layers[0].lines.size() == 1 && areas->layers[0].lines[0].points.size() == 3);
	CHECK(areas->layers[0].lines[0].width == 3 && areas->layers[0].lines[0].style == LineStyle::Solid && areas->layers[0].lines[0].northEast.lat == 51.1);
	CHECK(areas->areas == std::vector<std::string>({ "D200", "D201" }) && areas->layers[0].areas.size() == 1);
	CHECK(areas->layers[0].areas[0].corners.size() == 5 && areas->layers[0].areas[0].color == RGB(255, 0, 0) && areas->layers[0].areas[0].number == 0);
	CHECK(areas->problems.size() == 2);		// the place without a longitude and EGD201
	CHECK(BuildMapSet(AREAS, nullptr)->areas.size() == 2 && BuildMapSet(AREAS, nullptr)->layers[0].areas.empty());

	// They are switched on and off one by one, from a page that is there only with a map that has some.
	Console console;
	console.SetMaps(areas.get());
	console.settings.map = 1;
	console.Press(0);
	console.Press(12);
	CHECK(console.CurrentPage() == Page::Danger && console.Cells()[0].text == "D200" && console.Cells()[0].lit && console.Cells()[1].lit);
	console.Press(0);
	CHECK(console.settings.dangerAreas == 6 && !console.Cells()[0].lit && console.Cells()[1].lit);
	console.Press(0);
	CHECK(console.settings.dangerAreas == 7);
	console.Press(14);
	CHECK(console.CurrentPage() == Page::Maps && console.Cells()[12].text == "DANGER\nAREAS");
	console.Press(1);
	CHECK(console.settings.map == 2 && console.Cells()[12].text.empty());
	console.settings.insetMap = 1;
	CHECK(console.Cells()[12].text == "DANGER\nAREAS");
}

static const MapChoice* ChoiceNamed(const std::vector<MapChoice>& choices, const std::string& label)
{
	for (const MapChoice& choice : choices)
	{
		const MapChoice* const found = choice.label == label ? &choice : ChoiceNamed(choice.children, label);
		if (found != nullptr)
			return found;
	}
	return nullptr;
}

// What the user ticks in the map editor, and the file that it is kept in.
static void TestMapEdit(const std::string& folder)
{
	typedef std::vector<std::string> Texts;
	const std::vector<MapPlan> originals = ReadPlans(DEFINITIONS);
	CHECK(originals.size() == 2 && originals[1].name == "SECOND ONE" && originals[1].layers == Texts({ "coast", "other", "missing" }));
	const std::vector<MapPlan> read = ReadPlans(std::string(DEFINITIONS) + "MAP:2:TWO:other\r\nWITH:FIX:EGTE:green:FIELD:BOLD\r\nWITHOUT:FIX:EXMOR\r\nMAP:3:MINE:\r\nNOMAP:1\r\nNOMAP:8\r\n");
	CHECK(read.size() == 2 && read[0].number == 2 && read[0].name == "TWO" && read[0].with == Texts({ "FIX:EGTE:green:FIELD:BOLD" }) && read[0].without == Texts({ "FIX:EXMOR" }));
	CHECK(read[1].number == 3 && read[1].layers.empty());
	CHECK(WriteChanges(originals, originals).empty());
	CHECK(ReadPlans(DEFINITIONS + WriteChanges(read, originals)) == read);
	// The QFE of the user is in the same file, with maps or without them.
	CHECK(ReadQfe(WriteChanges(originals, originals, 0)) == 0 && ReadPlans(DEFINITIONS + WriteChanges(originals, originals, 0)) == originals);
	CHECK(ReadQfe(WriteChanges(read, originals, 12)) == 12 && ReadPlans(DEFINITIONS + WriteChanges(read, originals, 12)) == read);
	CHECK(ReadQfe(WriteChanges(read, originals)) == -1);

	// It is shown and left out by map, not by layer.
	const std::shared_ptr<const SectorData> sector = LoadSector(folder + "\\test.sct");
	std::shared_ptr<const MapSet> maps = BuildMapSet(DEFINITIONS, originals, sector.get());
	const std::vector<MapChoice> choices = ListChoices(*maps, sector.get());
	const auto choice = [&](const std::string& label) -> const MapChoice&
	{
		static const MapChoice none;
		const MapChoice* const found = ChoiceNamed(choices, label);
		CHECK(found != nullptr);
		return found == nullptr ? none : *found;
	};
	const auto change = [&](std::size_t map, const MapChoice& what, bool on)
	{
		std::vector<MapPlan> plans = maps->plans;
		plans[map] = Change(*maps, map, &originals[map], what, on);
		CHECK(ReadPlans(DEFINITIONS + WriteChanges(plans, originals)) == plans);
		maps = BuildMapSet(DEFINITIONS, plans, sector.get());
		CHECK(StateOf(what, KeysOn(*maps, map), maps->plans[map]) == (on ? Ticked::Yes : Ticked::No));
	};
	CHECK(choice("Fixes").children.size() == 1 && choice("Airports").children.size() == 1 && choice("Airspace (ARTCC)").children.size() == 3);
	CHECK(choice("Free text").children.size() == 5 && ChoiceNamed(choices, "VORs") == nullptr);
	change(1, choice("EXMOR"), false);
	CHECK(maps->plans[1].without == Texts({ "FIX:EXMOR" }) && maps->maps[1].without.size() == 1 && maps->maps[0].without.empty());
	CHECK(StateOf(choice("other"), KeysOn(*maps, 1), maps->plans[1]) == Ticked::Partly);
	change(1, choice("EXMOR"), true);
	CHECK(maps->plans == originals);
	// The other map does not have the layer, so it gets a line. The look is that of the map file.
	change(0, choice("EXMOR"), true);
	CHECK(maps->plans[0].with == Texts({ "FIX:EXMOR:green:FILLED:BOLD:ABOVE" }) && maps->maps[0].layers.size() == 2 && maps->layers[maps->maps[0].layers[1]].marks.size() == 1);
	change(0, choice("EGD100"), true);
	CHECK(maps->plans[0].with.size() == 2 && maps->maps[0].with[1].size() == 1);
	// With its layer, the line for it is not needed, and the layer is where the original has it.
	change(0, choice("other"), true);
	CHECK(maps->plans[0].with.size() == 1 && maps->plans[0].layers == Texts({ "coast", "other" }));
	change(0, choice("other"), false);
	change(0, choice("EGD100"), false);
	CHECK(maps->plans == originals);
	change(1, choice("coast"), false);
	CHECK(maps->plans[1].layers == Texts({ "other", "missing" }));
	change(1, choice("coast"), true);
	CHECK(maps->plans == originals);
	// A whole group of texts is one line, in place of one for a text of it.
	const MapChoice& group = choice("Airspace Bases");
	CHECK(group.children.size() == 1 && group.children[0].label.compare(0, 6, "FL65  ") == 0);
	change(0, group.children[0], true);
	CHECK(maps->plans[0].with.size() == 1 && maps->plans[0].with[0].compare(0, 25, "TEXT:Airspace Bases:FL65:") == 0 && maps->maps[0].with[0].size() == 1);
	change(0, group.children[0], false);
	change(0, group, true);
	CHECK(maps->plans[0].with == Texts({ "TEXTS:Airspace Bases:PLAIN:base" }));
	change(0, group, false);
	CHECK(maps->plans == originals);

	// A text that has moved a little is still found. What is gone can be taken off.
	std::vector<MapPlan> plans = originals;
	plans[0].with = { "TEXT:Airspace Bases:FL65:50.571:-3.460:PLAIN:green", "TEXT:Airspace Bases:FL65:51.571:-3.460:PLAIN:green", "FIX:GONE:green:OPEN:PLAIN" };
	maps = BuildMapSet(DEFINITIONS, plans, sector.get());
	const MapChoice missing = ListMissing(*maps, 0);
	CHECK(missing.children.size() == 2 && missing.children[1].line == "FIX:GONE:green:OPEN:PLAIN" && maps->maps[0].with[0].size() == 1);
	CHECK(StateOf(missing, KeysOn(*maps, 0), plans[0]) == Ticked::Yes);
	change(0, missing, false);
	CHECK(maps->plans[0].with == Texts({ plans[0].with[0] }));

	// Searching. A group with the words in its name is there with all that is in it.
	const auto count = [&](const char* words)
	{
		std::size_t items = 0;
		const std::function<void(const std::vector<MapChoice>&)> add = [&](const std::vector<MapChoice>& all)
		{
			for (const MapChoice& one : all)
			{
				items += one.key.empty() ? 0 : 1;
				add(one.children);
			}
		};
		add(FindChoices(choices, words));
		return items;
	};
	CHECK(count(" exmor ") == 2 && count("egd2") == 1 && count("smaa bases") == 1 && count("nothing") == 0 && count("") > 15);
	CHECK(FindChoices(choices, "fl65").size() == 1 && FindChoices(choices, "fl65")[0].children[0].line.empty());

	// A display without a sector file loses nothing of what was chosen before.
	maps = BuildMapSet(DEFINITIONS, read, nullptr);
	std::vector<MapPlan> kept = read;
	kept[0] = Change(*maps, 0, &originals[1], { "coast", "", "", "coast" }, true);
	CHECK(kept[0].layers == Texts({ "coast", "other" }) && kept[0].with == read[0].with && kept[0].without == read[0].without);

	// The file is replaced as a whole, and goes when there is nothing to keep.
	const std::string path = folder + "\\mine.txt";
	std::string text;
	CHECK(WriteWholeFile(path, "one") && WriteWholeFile(path, "two") && ReadWholeFile(path, text) && text == "two" && !FileExists(path + ".new"));
	CHECK(WriteWholeFile(path, "") && !FileExists(path) && WriteWholeFile(path, "") && !WriteWholeFile(folder + "\\none\\mine.txt", "one"));
}

// Whatever is ticked in whatever order, exactly that changes, and the file says the same.
static void TestAllEdits(const std::string& definitions, const SectorData* sector, int changes = 400)
{
	const std::vector<MapPlan> originals = ReadPlans(definitions);
	std::shared_ptr<const MapSet> maps = BuildMapSet(definitions, originals, sector);
	const std::vector<MapChoice> choices = ListChoices(*maps, sector);
	std::vector<const MapChoice*> all[3];		// by how much is in them
	const std::function<void(const std::vector<MapChoice>&, int)> gather = [&](const std::vector<MapChoice>& some, int depth)
	{
		for (const MapChoice& choice : some)
		{
			all[choice.children.empty() ? 2 : depth == 0 ? 0 : 1].push_back(&choice);
			gather(choice.children, depth + 1);
		}
	};
	gather(choices, 0);
	for (const MapChoice& choice : choices)
		std::printf("%s: %d\n", choice.label.c_str(), static_cast<int>(choice.children.size()));
	// Exeter has something of every kind. Far away there is less.
	CHECK(changes < 400 ? all[0].size() > 3 && all[1].size() > 20 && all[2].size() > 100 : all[0].size() == 12 && all[1].size() > 50 && all[2].size() > 1000);

	const std::function<void(const MapChoice&, MapKeys&)> keysOf = [&](const MapChoice& choice, MapKeys& keys)
	{
		if (!choice.key.empty())
			keys.insert(choice.key);
		for (const MapChoice& child : choice.children)
			keysOf(child, keys);
	};
	std::mt19937 random(1);
	const ULONGLONG start = GetTickCount64();
	int steps = 0;
	for (; steps < changes && GetTickCount64() - start < 20000; ++steps)
	{
		const std::size_t map = random() % maps->plans.size();
		const std::vector<const MapChoice*>& from = all[steps % 40 == 0 ? 0 : 1 + random() % 2];
		const MapChoice& choice = *from[random() % from.size()];
		MapKeys expected = KeysOn(*maps, map), chosen;
		keysOf(choice, chosen);
		const bool on = StateOf(choice, expected, maps->plans[map]) != Ticked::Yes;
		for (const std::string& key : chosen)
			if (on)
				expected.insert(key);
			else
				expected.erase(key);
		std::vector<MapPlan> plans = maps->plans;
		plans[map] = Change(*maps, map, &originals[map], choice, on);
		CHECK(ReadPlans(definitions + "\n" + WriteChanges(plans, originals)) == plans);
		maps = BuildMapSet(definitions, plans, sector);
		const MapKeys now = KeysOn(*maps, map);
		CHECK(now == expected && maps->problems.empty() && ListMissing(*maps, map).children.empty());
		if (now != expected)
			std::printf("%s %s on map %d\n", on ? "Ticking" : "Unticking", choice.label.c_str(), plans[map].number);
	}
	std::printf("%d changes in %d ms\n", steps, static_cast<int>(GetTickCount64() - start));
	CHECK(steps == changes);
}

// The profile names a sector file, one that has been replaced or moved, or none at all.
static void TestFindSector(const std::string& folder)
{
	typedef SectorSource::From From;
	const std::string root = folder + "\\find", pack = root + "\\UK\\Data\\Sector", empty = root + "\\empty";
	for (const std::string& made : { root, root + "\\UK", root + "\\UK\\Data", pack, root + "\\UK\\Exeter", empty })
		CreateDirectoryA(made.c_str(), NULL);
	for (const char* name : { "UK_2026_12.sct", "UK_2026_13.sct", "Gibraltar.sct" })
		std::ofstream(pack + "\\" + name, std::ios::binary) << SECTOR;
	const std::string profile = root + "\\UK\\Exeter\\test.prf", newest = pack + "\\UK_2026_13.sct";
	const auto find = [&](const std::string& chosen, const std::string& line, const std::vector<std::string>& packs)
	{
		std::ofstream(profile, std::ios::binary) << "Settings\tother\t1\r\n" << line;
		return FindSector(chosen, profile, packs);
	};

	SectorSource source = find("", "Settings\tsector\t" + pack + "\\UK_2026_12.sct\r\n", { pack });
	CHECK(source.from == From::Profile && SamePath(source.path, pack + "\\UK_2026_12.sct") && source.missing.empty());
	source = find("", "Settings\tsector\t\\..\\Data\\Sector\\UK_2026_10.sct\r\n", {});
	CHECK(source.from == From::Profile && SamePath(source.path, newest) && source.missing.empty());

	// Moved to where the profile does not say, as when the documents went to OneDrive.
	source = find("", "Settings\tsector\tC:\\Users\\nobody\\Documents\\EuroScope\\UK\\Data\\Sector\\UK.sct\r\n", { empty, pack });
	CHECK(source.from == From::Pack && SamePath(source.path, newest));
	CHECK(Describe(source, profile).find("There is no C:\\Users\\nobody") == 0 && Describe(source, profile).find("UK_2026_13.sct") != std::string::npos);
	// A new profile has no such line, and neither has one that is not known.
	source = find("", "", { empty, pack });
	CHECK(source.from == From::Pack && SamePath(source.path, newest) && source.missing.empty());
	CHECK(Describe(source, profile).find("No sector file is named in ") == 0);
	source = FindSector("", "", { pack });
	CHECK(source.from == From::Pack && SamePath(source.path, newest));
	source = find("", "", { empty, root + "\\nowhere" });
	CHECK(source.from == From::Nowhere && source.path.empty() && Describe(source, "").find(".rds sector") != std::string::npos);

	// The choice of the user comes first, for as long as it is there.
	source = find(pack + "\\Gibraltar.sct", "Settings\tsector\t" + newest + "\r\n", { pack });
	CHECK(source.from == From::Choice && SamePath(source.path, pack + "\\Gibraltar.sct"));
	source = find(empty + "\\gone.sct", "Settings\tsector\t" + newest + "\r\n", { pack });
	CHECK(source.from == From::Profile && SamePath(source.path, newest) && SamePath(source.missing, empty + "\\gone.sct"));

	bool beside = false;
	for (const std::string& made : PackSectorFolders(profile))
		beside = beside || SamePath(made, pack);
	CHECK(beside && !PackSectorFolders("").empty());
}

static void TestSettings()
{
	Settings settings;
	settings.map = 7;
	settings.range = 12.5;
	settings.ssr = false;
	settings.side = LabelSide::NorthWest;
	settings.insetPlace = InsetPlace::Point;
	settings.rnp = RnpFixes::Off;
	settings.insetMap = 3;
	settings.insetLat = 50.812345;
	settings.insetLon = -3.254321;
	settings.qnh = 1013;
	settings.lowerOn = false;
	settings.dangerAreas = 5;
	settings.codes[0].on = false;
	settings.codes[1] = { 7000, true, true };
	settings.codes[9] = { 1288, false, true };
	Settings loaded;
	for (const auto& value : settings.Save())
	{
		CHECK(value.second.find(':') == std::string::npos);
		loaded.Load(value.first, value.second);
	}
	CHECK(loaded.map == 7 && loaded.range == 12.5 && !loaded.ssr && loaded.side == LabelSide::NorthWest);
	CHECK(loaded.insetPlace == InsetPlace::Point && Near(loaded.insetLat, 50.812345, 1e-4) && Near(loaded.insetLon, -3.254321, 1e-4));
	CHECK(loaded.rnp == RnpFixes::Off && loaded.insetMap == 3);
	CHECK(loaded.upperOn && !loaded.lowerOn && loaded.dangerAreas == 5);
	CHECK(loaded.qnh == 0);
	for (int i = 0; i < CODE_FILTERS; ++i)
		CHECK(loaded.codes[i].code == settings.codes[i].code && loaded.codes[i].out == settings.codes[i].out && loaded.codes[i].on == settings.codes[i].on);
	CHECK(loaded.codes[1].code == 7000 && loaded.codes[1].out && loaded.codes[9].code == 1288 && loaded.codes[9].on && !loaded.codes[0].on);
	loaded.Load("Range", "rubbish");
	CHECK(loaded.range == 12.5);
	loaded.Load("Range", "100000");
	CHECK(loaded.range == 250.0);
	loaded.Load("Inset", "77");
	CHECK(loaded.insetPlace == InsetPlace::Nothing);
	CHECK(Settings::Names().size() == settings.Save().size());
}

static std::size_t CellNamed(const Console& console, const std::string& text)
{
	const std::vector<Cell> cells = console.Cells();
	for (std::size_t i = 0; i < cells.size(); ++i)
		if (cells[i].text == text)
			return i;
	return 99;
}

static void Enter(Console& console, const char* keys)
{
	for (; *keys != '\0'; ++keys)
		console.PressKey(*keys);
	console.Accept();
}

static void TestConsole()
{
	const std::shared_ptr<const MapSet> maps = BuildMapSet(DEFINITIONS, nullptr);
	Console console;
	console.SetMaps(maps.get());

	// Every page has sixteen cells and a way back.
	for (int page = 0; page <= static_cast<int>(Page::Target); ++page)
	{
		if (page == static_cast<int>(Page::Rnp) || page == static_cast<int>(Page::InsetMap) || page == static_cast<int>(Page::Danger))
			continue;		// not with every map, see TestRnp and TestMaps
		Console other;
		other.SetMaps(maps.get());
		if (page == static_cast<int>(Page::Target))
			other.Select("ABC");
		else if (page == static_cast<int>(Page::Code))
		{
			other.Press(CellNamed(other, "FILTER\nSETUP"));
			other.Press(4);
		}
		else if (page != 0)
		{
			if (page == static_cast<int>(Page::Range) || page == static_cast<int>(Page::Rings))
			{
				other.Press(CellNamed(other, "ENG"));
				CHECK(other.CurrentPage() == Page::Engineering);
			}
			const Page from = other.CurrentPage();
			for (std::size_t i = 0; i < 16 && other.CurrentPage() == from; ++i)
				if (other.Cells()[i].action == Action::Go && static_cast<int>(other.Cells()[i].value) == page)
					other.Press(i);
		}
		CHECK(static_cast<int>(other.CurrentPage()) == page);
		CHECK(other.Cells().size() == 16);
		if (page != 0)
		{
			other.Press(15);
			CHECK(other.CurrentPage() == Page::Main);
		}
	}
	console.Press(99);
	CHECK(console.CurrentPage() == Page::Main);

	// The sixteen buttons of the real display, in their places.
	const char* const names[] = { "MAPS", "QNH\nENTRY", "CODE\nCALLSIGN", "PAGE\nSELECT", "FILTER\nSELECT", "FILTER\nSETUP", "LABELS", "CHAN\nSELECT",
		"RANGE\n+", "RANGE\n-", "CURSOR\nCONTROL", "TRAILS\nVECTORS", "", "DEFAULT", "ALARM\nACK", "ENG" };
	for (std::size_t i = 0; i < 16; ++i)
		CHECK(console.Cells()[i].text == names[i] && !console.Cells()[i].lit);

	// Range from the menu and from the keypad. Both ask for it.
	console.Press(CellNamed(console, "ENG"));
	console.Press(CellNamed(console, "RANGE"));
	console.Press(CellNamed(console, "20"));
	CHECK(console.settings.range == 20.0);
	std::vector<Request> requests = console.TakeRequests();
	CHECK(requests.size() == 1 && requests[0].kind == Request::Kind::Range);
	CHECK(console.TakeRequests().empty());
	// Step by step, to the next one of the list from any range and no further than its ends.
	console.Press(15);
	const auto steps = [&](const char* cell, std::initializer_list<double> expected)
	{
		for (double range : expected)
		{
			console.Press(CellNamed(console, cell));
			const std::vector<Request> asked = console.TakeRequests();
			CHECK(console.settings.range == range && asked.size() == 1 && asked[0].kind == Request::Kind::Range);
		}
	};
	// Plus zooms in and minus zooms out.
	steps("RANGE\n-", { 30, 40, 50 });
	steps("RANGE\n+", { 40, 30 });
	console.settings.range = 37.3;
	steps("RANGE\n-", { 40 });
	console.settings.range = 37.3;
	steps("RANGE\n+", { 30, 20, 15, 10, 5 });
	console.Press(CellNamed(console, "RANGE\n+"));
	CHECK(console.settings.range == 5.0 && console.TakeRequests().empty());
	console.settings.range = 200.0;
	console.Press(CellNamed(console, "RANGE\n-"));
	CHECK(console.settings.range == 200.0 && console.TakeRequests().empty());
	steps("RANGE\n+", { 120, 100 });

	console.Press(CellNamed(console, "ENG"));
	console.Press(CellNamed(console, "RANGE"));
	console.Press(CellNamed(console, "OTHER"));
	CHECK(console.HasKeypad() && console.Title() == "RANGE");
	Enter(console, "1.2.2");
	CHECK(Near(console.settings.range, 1.22, 1e-9));
	CHECK(console.CurrentPage() == Page::Main);

	// What does not make sense is refused and says why.
	console.SetClock("18:31");
	console.Press(CellNamed(console, "QNH\nENTRY"));
	Enter(console, "2000");
	CHECK(console.HasKeypad() && console.settings.qnh == 0 && console.CurrentPrompt("").text == "QNH is 940 to 1060");
	console.PressKey('.');
	CHECK(console.Entry().empty());
	Enter(console, "1013");
	CHECK(console.settings.qnh == 1013 && !console.HasKeypad());
	// It keeps the time it was entered at, and without it the time is that of the METAR.
	console.SetClock("18:32");
	Status status;
	status.metarQnh = 1009;
	status.metarTime = "18:20";
	CHECK(QnhInUse(console.settings, status) == 1013 && QnhTime(console.settings, status) == "18:31");
	CHECK(QnhInUse(Settings(), status) == 1009 && QnhTime(Settings(), status) == "18:20");
	console.Press(CellNamed(console, "QNH\nENTRY"));
	console.Accept();
	CHECK(console.settings.qnh == 0 && !console.HasKeypad());
	console.Press(CellNamed(console, "QNH\nENTRY"));
	console.PressKey('1');
	console.Clear();
	CHECK(console.HasKeypad() && console.Entry().empty());
	console.Clear();
	CHECK(!console.HasKeypad());

	console.Press(CellNamed(console, "MAPS"));
	CHECK(CellNamed(console, "SECOND\nONE") == 1);
	console.Press(1);
	CHECK(console.settings.map == 2);
	console.Press(CellNamed(console, "NUMBER"));
	Enter(console, "9");
	CHECK(console.settings.map == 2 && console.HasKeypad());
	Enter(console, "1");
	CHECK(console.settings.map == 1);

	console.Press(CellNamed(console, "FILTER\nSETUP"));
	console.Press(0);
	Enter(console, "0");
	CHECK(console.HasKeypad() && console.settings.upper == 195);
	Enter(console, "100");
	CHECK(console.settings.upper == 100);

	for (int flag = 0; flag < 5; ++flag)
	{
		const bool lit = console.FlagLit(flag);
		console.PressFlag(flag);
		CHECK(console.FlagLit(flag) == !lit);
	}
	console.PressFlag(7);

	// The levels are left out one by one or together.
	console.Press(CellNamed(console, "FILTER\nSELECT"));
	CHECK(console.Cells()[0].text == "UPPER\n100" && console.Cells()[0].lit && console.Cells()[1].text == "LOWER\n000" && console.Cells()[1].lit);
	console.Press(0);
	CHECK(!console.settings.upperOn && console.settings.lowerOn && !console.Cells()[0].lit);
	console.Press(1);
	CHECK(!console.settings.lowerOn && !console.settings.upperOn && console.Cells()[2].lit == console.settings.override);
	console.Press(0);
	console.Press(1);
	console.Press(15);
	CHECK(console.settings.upperOn && console.settings.lowerOn);

	// Both radars, the callsigns, and vectors in seconds.
	console.Press(CellNamed(console, "CHAN\nSELECT"));
	const bool primary = console.settings.primary, ssr = console.settings.ssr;
	console.Press(0);
	CHECK(console.settings.primary == !primary && console.settings.ssr == ssr && console.Cells()[0].lit == !primary);
	console.Press(1);
	CHECK(console.settings.primary == !primary && console.settings.ssr == !ssr);
	console.Press(15);
	const bool named = console.settings.conversion;
	console.Press(CellNamed(console, "CODE\nCALLSIGN"));
	CHECK(console.settings.conversion == !named && console.CurrentPage() == Page::Main && console.FlagLit(2) == !named);
	console.Press(CellNamed(console, "TRAILS\nVECTORS"));
	console.Press(CellNamed(console, "120s"));
	CHECK(console.settings.vector == 2 && console.Cells()[11].lit && !console.Cells()[9].lit);
	console.Press(9);
	CHECK(console.settings.vector == 0 && console.Cells()[9].lit);
	console.Press(3);
	CHECK(console.settings.ssrTrail == 50 && console.settings.primaryTrail == 25);
	console.Press(15);

	// The prompt over the menu, which a place that has to be marked comes before.
	CHECK(console.CurrentPrompt("").text == "Select target" && console.CurrentPrompt("BEE1").buttons[2] == "Handoff");
	CHECK(console.CurrentPrompt("", true).text == "Select function" && console.CurrentPrompt("", true).buttons[0] == "Select");

	// The rest of ENG.
	console.TakeRequests();
	console.Press(CellNamed(console, "ENG"));
	console.Press(CellNamed(console, "DISPLAY\nSETTINGS"));
	requests = console.TakeRequests();
	CHECK(requests.size() == 1 && requests[0].kind == Request::Kind::Settings);
	console.Press(CellNamed(console, "WIND"));
	CHECK(console.settings.wind && console.Cells()[CellNamed(console, "WIND")].lit && !console.settings.pressure && !console.settings.rvr);
	console.Press(CellNamed(console, "PRESSURE"));
	console.Press(CellNamed(console, "RVR"));
	CHECK(console.settings.pressure && console.settings.rvr && console.Cells()[CellNamed(console, "RVR")].lit && console.Cells()[CellNamed(console, "PRESSURE")].lit);
	console.Press(CellNamed(console, "PRESSURE"));
	CHECK(console.settings.wind && !console.settings.pressure && console.settings.rvr);
	console.settings.rvrX = 0.25;
	console.Press(15);

	// The usual settings, but not at one touch, and without the looks or what is true of today.
	console.settings.qnh = 1001;
	console.settings.qnhTime = "10:11";
	console.settings.dangerAreas = 2;
	console.settings.panelText = 120;
	console.settings.range = 77.0;
	console.settings.speed = true;
	console.offsets["BEE1"] = { 5, 5 };
	console.Press(CellNamed(console, "DEFAULT"));
	CHECK(console.CurrentPage() == Page::Default && console.settings.range == 77.0 && console.TakeRequests().empty());
	console.Press(CellNamed(console, "RESTORE"));
	requests = console.TakeRequests();
	CHECK(console.CurrentPage() == Page::Main && requests.size() == 1 && requests[0].kind == Request::Kind::Centre && Near(requests[0].centre.lat, 50.73, 1e-9));
	Settings usual;
	usual.dangerAreas = 2;
	usual.panelText = 120;
	usual.wind = usual.rvr = true;
	usual.rvrX = 0.25;
	CHECK(console.settings.Save() == usual.Save() && console.settings.qnh == 1001 && console.settings.qnhTime == "10:11" && console.offsets.empty());

	// A message that is acknowledged stays away until it ends, and says so again the next time.
	const std::vector<Alert> one = { { 28, false, "Network" } }, both = { { 1, true, "Emergency" }, { 28, false, "Network" } };
	console.SetAlerts(one);
	CHECK(console.Alerts().size() == 1);
	console.Press(CellNamed(console, "ALARM\nACK"));
	CHECK(console.Alerts().empty());
	console.SetAlerts(one);
	CHECK(console.Alerts().empty());
	console.SetAlerts(both);
	CHECK(console.Alerts().size() == 1 && console.Alerts()[0].text == "Emergency");
	console.SetAlerts({});
	console.SetAlerts(one);
	CHECK(console.Alerts().size() == 1);
	console.settings = Settings();

	// Selecting opens the target page and orders name the aircraft.
	console.Click(MouseButton::Left, EXETER, "");
	CHECK(console.Selected().empty());
	console.Click(MouseButton::Left, EXETER, "BEE1");
	CHECK(console.Selected() == "BEE1" && console.CurrentPage() == Page::Target);
	console.TakeRequests();
	console.Press(CellNamed(console, "LEVEL"));
	requests = console.TakeRequests();
	CHECK(requests.size() == 1 && requests[0].kind == Request::Kind::Order && requests[0].order == Order::Level && requests[0].callsign == "BEE1");
	console.Click(MouseButton::Right, EXETER, "BEE2");
	requests = console.TakeRequests();
	CHECK(console.Selected() == "BEE2" && requests.size() == 1 && requests[0].order == Order::Handoff && requests[0].callsign == "BEE2");

	// Centring on the radar is not centring on the selected aircraft.
	console.Press(15);
	console.Press(CellNamed(console, "CURSOR\nCONTROL"));
	console.Press(CellNamed(console, "CENTRE\nRADAR"));
	requests = console.TakeRequests();
	CHECK(requests.size() == 1 && requests[0].callsign.empty() && Near(requests[0].centre.lat, 50.73, 1e-9));
	console.Press(CellNamed(console, "CENTRE\nPOINT"));
	CHECK(console.Mode() == Pointer::Centre && console.Cells()[5].lit && !console.Cells()[0].lit);
	CHECK(console.CurrentPrompt("", true).text == "Mark new centre");
	console.Click(MouseButton::Left, { 51.0, -3.0 }, "BEE1");
	requests = console.TakeRequests();
	CHECK(requests.size() == 1 && requests[0].callsign.empty() && requests[0].centre.lat == 51.0 && console.Mode() == Pointer::Select);

	// A line from an aircraft to a place, and one that is given up.
	console.Press(15);
	console.Press(CellNamed(console, "CURSOR\nCONTROL"));
	console.Press(0);
	CHECK(console.Mode() == Pointer::LineStart && console.Pending() == nullptr);
	console.Click(MouseButton::Left, EXETER, "BEE1");
	CHECK(console.Pending() != nullptr && console.Pending()->callsign == "BEE1");
	console.Click(MouseButton::Left, { 51.0, -3.0 }, "");
	CHECK(console.Lines().size() == 1 && console.Mode() == Pointer::Select);
	console.Press(0);
	console.Click(MouseButton::Right, EXETER, "BEE1");
	CHECK(console.Mode() == Pointer::Select && console.Lines().size() == 1);
	for (int i = 0; i < 12; ++i)
	{
		console.Press(0);
		console.Click(MouseButton::Left, EXETER, "");
		console.Click(MouseButton::Left, EXETER, "");
	}
	CHECK(console.Lines().size() == 8);
	console.Press(CellNamed(console, "CLEAR\nALL"));
	CHECK(console.Lines().empty());

	// Aircraft that have gone take their lines, labels and selection with them.
	Traffic traffic(1);
	traffic[0].callsign = "BEE1";
	console.Press(0);
	console.Click(MouseButton::Left, EXETER, "BEE1");
	console.Click(MouseButton::Left, EXETER, "BEE2");
	console.offsets["BEE2"] = { 10, 10 };
	console.offsets["BEE1"] = { 20, 20 };
	console.Forget(traffic);
	CHECK(console.Lines().empty() && console.offsets.size() == 1 && console.Selected().empty());
}

// The RNP fixes that a map shows, and another map in the inset.
static void TestRnp()
{
	const char* const definitions =
		"COLOUR:c:1:2:3\nRADAR:50.7:-3.4:60\nAIRFIELD:EGTE\n"
		"LAYER:base\nMARK:TOWN:50.8:-3.4:T:c\nLAYER:west:08\nMARK:TOWN:50.7:-3.7:W:c\nLAYER:east:26\nMARK:TOWN:50.8:-3.1:E:c\n"
		"MAP:1:PLAIN:base\nMAP:2:WITH:base,rnp\nMAP:3:WEST:base,west\n";
	const std::shared_ptr<const MapSet> maps = BuildMapSet(definitions, nullptr);
	typedef std::vector<std::size_t> Layers;
	CHECK(maps->problems.empty() && maps->approaches == std::vector<std::string>({ "08", "26" }));
	CHECK(maps->Find(2)->layers == Layers({ 0 }) && maps->Find(2)->approaches == Layers({ 1, 2 }));
	CHECK(maps->Find(3)->layers == Layers({ 0, 1 }) && maps->Find(3)->approaches.empty());
	CHECK(BuildMapSet("LAYER:base\nMAP:1:ONE:base,rnp\n", nullptr)->problems.size() == 1);

	Console console;
	CHECK(console.Layers(false).empty());
	console.SetMaps(maps.get());
	CHECK(console.Layers(false).empty() && console.Layers(true).empty());		// there is no map 4

	// On its own it follows the runway in use, whichever way round and also when there are two.
	console.settings.map = 2;
	CHECK(console.Layers(false) == Layers({ 0 }));
	console.SetArrivals({ "26" });
	CHECK(console.Layers(false) == Layers({ 0, 2 }) && console.Layers(true) == Layers({ 0, 2 }));
	console.SetArrivals({ "08" });
	CHECK(console.Layers(false) == Layers({ 0, 1 }));
	console.SetArrivals({ "26", "08" });
	CHECK(console.Layers(false) == Layers({ 0, 1, 2 }));

	console.Press(CellNamed(console, "MAPS"));
	console.Press(CellNamed(console, "RNP\nFIXES"));
	CHECK(console.CurrentPage() == Page::Rnp && console.Cells().size() == 16);
	CHECK(CellNamed(console, "AUTO\n26 08") == 0 && console.Cells()[0].lit);
	console.SetArrivals({ "26" });
	CHECK(CellNamed(console, "AUTO\n26") == 0);
	console.SetArrivals({});
	CHECK(CellNamed(console, "AUTO\n--") == 0);
	console.SetArrivals({ "26" });
	const std::pair<const char*, Layers> choices[] = { { "08", { 0, 1 } }, { "26", { 0, 2 } }, { "BOTH", { 0, 1, 2 } }, { "OFF", { 0 } },
		{ "AUTO\n26", { 0, 2 } } };
	for (const auto& choice : choices)
	{
		const std::size_t cell = CellNamed(console, choice.first);
		console.Press(cell);
		CHECK(console.Layers(false) == choice.second && console.Layers(true) == choice.second);
		int lit = 0;
		for (const Cell& other : console.Cells())
			lit += other.lit ? 1 : 0;
		CHECK(lit == 1 && console.Cells()[cell].lit);
	}

	// A map that names a runway shows it whatever was chosen. There is nothing to choose then.
	console.settings.rnp = RnpFixes::Second;
	console.Press(CellNamed(console, "MAPS"));
	CHECK(console.CurrentPage() == Page::Maps);
	console.Press(CellNamed(console, "WEST"));
	CHECK(console.Layers(false) == Layers({ 0, 1 }) && CellNamed(console, "RNP\nFIXES") == 99);
	console.Press(CellNamed(console, "MAIN"));

	// The inset is the same as the main map until it is given one of its own.
	console.Press(CellNamed(console, "PAGE\nSELECT"));
	console.Press(CellNamed(console, "MAP"));
	CHECK(console.CurrentPage() == Page::InsetMap && console.Cells().size() == 16);
	CHECK(console.Cells()[0].text == "AS MAIN" && console.Cells()[0].lit && console.Layers(true) == Layers({ 0, 1 }));
	console.Press(CellNamed(console, "WITH"));
	CHECK(console.settings.insetMap == 2 && console.settings.map == 3 && !console.Cells()[0].lit && console.Cells()[2].lit);
	CHECK(console.Layers(true) == Layers({ 0, 2 }) && console.Layers(false) == Layers({ 0, 1 }));
	console.settings.map = 1;
	CHECK(console.Layers(true) == Layers({ 0, 2 }) && console.Layers(false) == Layers({ 0 }));
	console.Press(CellNamed(console, "PAGE\nSELECT"));
	CHECK(console.CurrentPage() == Page::Top);
	console.Press(CellNamed(console, "MAIN"));
	// The choice of fixes is there for the inset alone, too.
	console.Press(CellNamed(console, "MAPS"));
	CHECK(CellNamed(console, "RNP\nFIXES") == 13);
	console.Press(CellNamed(console, "MAIN"));
	console.Press(CellNamed(console, "PAGE\nSELECT"));
	console.Press(CellNamed(console, "MAP"));
	console.Press(CellNamed(console, "AS MAIN"));
	CHECK(console.settings.insetMap == 0 && console.Layers(true) == Layers({ 0 }));

	// A file of the user with many maps leaves the last row alone.
	std::string many = definitions;
	for (int number = 4; number <= 20; ++number)
		many += "MAP:" + std::to_string(number) + ":M" + std::to_string(number) + ":base,rnp\n";
	const std::shared_ptr<const MapSet> large = BuildMapSet(many, nullptr);
	console.SetMaps(large.get());
	console.settings.map = 20;
	CHECK(console.Cells()[13].text == "M13" && console.Cells()[14].text == "PAGE\nSELECT" && console.Cells()[15].text == "MAIN");
	console.Press(15);
	console.Press(CellNamed(console, "MAPS"));
	CHECK(console.Cells()[10].text == "M11" && console.Cells()[11].text == "EDIT\nMAPS" && console.Cells()[12].text.empty() && console.Cells()[13].text == "RNP\nFIXES" && console.Cells()[14].text == "NUMBER");
}

static void TestLabels()
{
	CHECK(LevelText(3000, 0) == "030");
	CHECK(LevelText(3000, 1013) == "A30");
	CHECK(LevelText(3600, 990) == "A30");		// 23 hPa below standard is 635 ft
	CHECK(LevelText(3900, 1013) == "039");
	CHECK(LevelText(31500, 1013) == "315");
	CHECK(LevelText(100, 980) == "A-08");
	CHECK(TransitionLevel(0) == 0 && TransitionLevel(1013) == 45 && TransitionLevel(1014) == 40);
	CHECK(TransitionLevel(1050) == 30 && TransitionLevel(1049) == 35 && TransitionLevel(958) == 60);

	Settings settings;
	Target target;
	target.callsign = "EXS4PB";
	target.squawk = "0402";
	target.secondary = target.modeC = target.correlated = true;
	target.flightLevel = 3600;
	target.verticalSpeed = -900;
	target.groundSpeed = 210;
	target.type = "B738";
	target.destination = "EGTE";
	target.clearedLevel = 2600;
	Label label = MakeLabel(target, settings, 0, false);
	CHECK(!label.reduced && label.lines.size() == 2);
	CHECK(label.lines[0].text == "EXS4PB" && label.lines[1].text == "036" && label.lines[1].trend == Trend::Down);
	label = MakeLabel(target, settings, 0, true);
	CHECK(label.lines.size() == 4 && label.lines[2].text == "G210" && label.lines[3].text == "B738 EGTE A26");

	// Codes in place of callsigns: without conversion, when asked for, and without a plan.
	settings.unconverted = true;
	CHECK(MakeLabel(target, settings, 0, false).lines[0].text == "0402");
	settings.unconverted = false;
	settings.conversion = false;
	CHECK(MakeLabel(target, settings, 0, false).lines[0].text == "0402");
	settings.conversion = true;
	target.correlated = false;
	CHECK(MakeLabel(target, settings, 0, false).lines[0].text == "0402");
	label = MakeLabel(target, settings, 0, true);
	CHECK(label.lines.size() == 4 && label.lines[3].text == "EXS4PB");

	target.flightLevel = 37000;
	label = MakeLabel(target, settings, 0, false);
	CHECK(label.reduced && label.lines.size() == 1 && label.lines[0].text == "U");
	CHECK(!MakeLabel(target, settings, 0, true).reduced);
	target.squawk = "7700";
	CHECK(!MakeLabel(target, settings, 0, false).reduced);
	target.squawk = "2207";
	target.mine = true;
	CHECK(!MakeLabel(target, settings, 0, false).reduced);
	target.mine = false;
	settings.override = true;
	CHECK(!MakeLabel(target, settings, 0, false).reduced);
	settings.override = false;
	settings.upperOn = false;
	CHECK(!MakeLabel(target, settings, 0, false).reduced);
	settings.lower = 100;
	target.flightLevel = 2000;
	CHECK(MakeLabel(target, settings, 0, false).lines[0].text == "L");
	settings.lowerOn = false;
	settings.upperOn = true;
	CHECK(!MakeLabel(target, settings, 0, false).reduced);
	settings.lowerOn = true;
	// Without mode C nothing is known about the level, so nothing is hidden.
	target.modeC = false;
	label = MakeLabel(target, settings, 0, false);
	CHECK(!label.reduced && label.lines.size() == 1);
}

static void TestCommands()
{
	const std::shared_ptr<const MapSet> maps = BuildMapSet(DEFINITIONS, nullptr);
	Console console;
	console.SetMaps(maps.get());
	CHECK(console.Command("range", "60") && console.settings.range == 60.0 && !console.HasKeypad());
	CHECK(console.TakeRequests().size() == 1);
	CHECK(console.Command("map", "2") && console.settings.map == 2);
	CHECK(console.Command("qnh", "1009") && console.settings.qnh == 1009);
	CHECK(console.Command("map", "77") && console.settings.map == 2 && console.HasKeypad());
	CHECK(!console.Command("nothing", "1"));

	// A selection made in EuroScope does not take the menu away from what it is at.
	console.Command("map", "1");
	console.Press(CellNamed(console, "ENG"));
	console.Press(CellNamed(console, "RINGS"));
	console.Follow("BEE1");
	CHECK(console.Selected() == "BEE1" && console.CurrentPage() == Page::Rings);
	console.Press(15);
	CHECK(CellNamed(console, "TARGET") == 12);
	console.Press(12);
	CHECK(console.CurrentPage() == Page::Target);
	console.Follow("");
	CHECK(console.CurrentPage() == Page::Main);
}

static void TestCodeFilters()
{
	CHECK(CodeText(0) == "0000" && CodeText(7000) == "7000" && CodeText(88) == "00AA" && CodeText(ANY_CODE) == "AAAA");

	const auto hidden = [](const char* squawk, const Settings& settings)
	{
		Target target;
		target.secondary = true;
		target.squawk = squawk;
		return IsHidden(target, settings);
	};
	// As in the picture, where nothing is hidden.
	Settings settings;
	CHECK(!hidden("7000", settings) && !hidden("0000", settings) && !hidden("", settings) && !HidesCodes(settings));

	// One code out of all, and only while its filter is on.
	settings.codes[1] = { 7000, true, false };
	CHECK(!hidden("7000", settings) && !HidesCodes(settings));
	settings.codes[1].on = true;
	CHECK(hidden("7000", settings) && !hidden("7001", settings) && !hidden("0402", settings) && !hidden("", settings) && HidesCodes(settings));

	// A stands for any digit in its place. OUT wins from IN.
	settings.codes[1].code = 488;
	CHECK(hidden("0402", settings) && hidden("0477", settings) && !hidden("0502", settings) && !hidden("1402", settings) && !hidden("7000", settings));
	settings.codes[2] = { 402, false, true };
	CHECK(hidden("0402", settings));

	// Without a filter for all codes, only those of the IN filters that are on.
	settings.codes[0].on = settings.codes[1].on = false;
	settings.codes[3] = { 1288, false, true };
	CHECK(!hidden("0402", settings) && !hidden("1234", settings) && hidden("0403", settings) && hidden("7000", settings) && hidden("", settings) && HidesCodes(settings));
	settings.codes[2].on = settings.codes[3].on = false;
	CHECK(!hidden("0403", settings) && !HidesCodes(settings));

	// Never one in trouble, identing, tracked by me or on its way to me.
	settings.codes[4] = { ANY_CODE, true, true };
	CHECK(hidden("0402", settings) && !hidden("7500", settings) && !hidden("7600", settings) && !hidden("7700", settings));
	for (bool Target::*reason : { &Target::mine, &Target::offered, &Target::ident })
	{
		Target target;
		target.squawk = "0402";
		CHECK(IsHidden(target, settings));
		target.*reason = true;
		CHECK(!IsHidden(target, settings));
	}
	settings.override = true;
	CHECK(!hidden("0402", settings));
}

static void TestFilterPage()
{
	const std::shared_ptr<const MapSet> maps = BuildMapSet(DEFINITIONS, nullptr);
	Console console;
	console.SetMaps(maps.get());
	CodeFilter& second = console.settings.codes[1];
	const auto row = [&](std::size_t number)
	{
		const FilterRow one = console.FilterPage()[number];
		return one.cells[0] + "|" + one.cells[1] + "|" + one.cells[2] + "|" + one.cells[3] + (one.level ? "|level" : "");
	};
	CHECK(console.FilterPage().size() == static_cast<std::size_t>(FILTER_ROWS));
	CHECK(row(0) == "UFL|195||ON|level" && row(1) == "LFL|000||ON|level" && row(2) == "CF01|AAAA|IN|ON" && row(3) == "CF02|0000|IN|OFF");
	CHECK(row(11) == "CF10|0000|IN|OFF" && row(12) == "VF01|--------||---" && row(19) == "VF08|--------||---");

	// In place of the inset, until a place is chosen for that again.
	console.Press(CellNamed(console, "PAGE\nSELECT"));
	console.Press(CellNamed(console, "FILTERS"));
	CHECK(console.settings.insetPlace == InsetPlace::Filters && console.Cells()[CellNamed(console, "FILTERS")].lit && !console.Cells()[2].lit);
	console.Press(CellNamed(console, "AIRFIELD"));
	CHECK(console.settings.insetPlace == InsetPlace::Airfield && !console.Cells()[CellNamed(console, "FILTERS")].lit);
	console.Press(15);

	// A code is keyed in without 8 and 9, and with A where the point is.
	console.Press(CellNamed(console, "FILTER\nSETUP"));
	console.Press(CellNamed(console, "CF02\n0000"));
	CHECK(console.CurrentPage() == Page::Code && console.Cells()[2].lit && !console.Cells()[3].lit && !console.Cells()[4].lit);
	console.Press(CellNamed(console, "CODE\n0000"));
	CHECK(console.CurrentPage() == Page::EnterCode && console.HasKeypad() && console.Title() == "CF02" && std::strlen(console.Keys()) == 12);
	CHECK(std::strpbrk(console.Keys(), "89.") == nullptr && console.Keys()[11] == 'A');
	Enter(console, "89. 70");
	CHECK(console.HasKeypad() && second.code == 0 && console.CurrentPrompt("", false).text.find("four digits") != std::string::npos);
	Enter(console, "70A07");		// no fifth digit
	CHECK(second.code == 7080 && !console.HasKeypad() && console.CurrentPage() == Page::Code && CellNamed(console, "CODE\n70A0") == 1);
	console.Press(CellNamed(console, "CODE\n70A0"));
	console.Clear();
	CHECK(console.CurrentPage() == Page::Code && second.code == 7080);
	console.Press(CellNamed(console, "OUT"));
	console.Press(CellNamed(console, "ON"));
	CHECK(second.out && second.on && console.Cells()[3].lit && !console.Cells()[2].lit && console.Cells()[4].lit && row(3) == "CF02|70A0|OUT|ON");
	console.Press(CellNamed(console, "IN"));
	CHECK(!second.out);
	console.Press(CellNamed(console, "OUT"));

	// The main menu tells that aircraft are left out, unless O'RIDE is on.
	console.Press(15);
	CHECK(console.Cells()[CellNamed(console, "FILTER\nSELECT")].lit);
	console.settings.override = true;
	CHECK(!console.Cells()[CellNamed(console, "FILTER\nSELECT")].lit);
	console.settings.override = false;
	console.Press(CellNamed(console, "FILTER\nSELECT"));
	CHECK(console.Cells()[4].lit && console.Cells()[5].lit && !console.Cells()[6].lit && CellNamed(console, "CF10\n0000") == 13);
	console.Press(CellNamed(console, "CF02\n70A0"));
	CHECK(!second.on && !console.Cells()[5].lit);
	console.Press(15);
	CHECK(!console.Cells()[CellNamed(console, "FILTER\nSELECT")].lit);

	// On the page itself.
	console.PressFilter(3, 3);
	console.PressFilter(3, 2);
	CHECK(second.on && !second.out && console.CurrentPage() == Page::Main);
	console.PressFilter(11, 0);
	CHECK(console.Title() == "CF10");
	Enter(console, "1234");
	CHECK(console.settings.codes[9].code == 1234 && second.code == 7080);
	console.PressFilter(0, 1);
	Enter(console, "290");
	console.PressFilter(1, 0);
	CHECK(console.CurrentPage() == Page::EnterLower);
	Enter(console, "20");
	console.PressFilter(0, 3);
	CHECK(row(0) == "UFL|290||OFF|level" && row(1) == "LFL|020||ON|level");
	console.PressFilter(1, 3);
	CHECK(!console.settings.lowerOn && !console.settings.upperOn);
	const auto before = console.settings.Save();
	for (int column = 0; column < FILTER_COLUMNS; ++column)
		for (int nothing : { -1, 12, 19, 20 })
			console.PressFilter(nothing, column);
	console.PressFilter(0, 2);
	CHECK(console.settings.Save() == before && console.CurrentPage() == Page::Main);

	// The commands. What does not fit in a code is refused, and not cut short.
	CHECK(console.Command("cf10", "04aa") && console.settings.codes[9].code == 488 && !console.HasKeypad());
	CHECK(console.Command("cf3", "7000") && console.Command("cf3", "out") && console.Command("cf3", "on"));
	CHECK(row(4) == "CF03|7000|OUT|ON" && console.Command("cf3", "in") && console.Command("cf3", "off") && row(4) == "CF03|7000|IN|OFF");
	for (const char* wrong : { "70001", "7008", "700", "70009", "", "9" })
	{
		CHECK(console.Command("cf3", wrong) && console.HasKeypad() && console.settings.codes[2].code == 7000);
		CHECK(console.Entry().empty() && console.CurrentPrompt("", false).text.find("four digits") != std::string::npos);
		console.Clear();
	}
	CHECK(!console.Command("cf0", "7000") && !console.Command("cf11", "7000") && !console.Command("cf", "7000"));

	console.Press(15);
	console.Press(CellNamed(console, "DEFAULT"));
	console.Press(CellNamed(console, "RESTORE"));
	CHECK(row(2) == "CF01|AAAA|IN|ON" && row(3) == "CF02|0000|IN|OFF" && row(11) == "CF10|0000|IN|OFF");
}

static void TestMetar()
{
	CHECK(QnhOfMetar("EGTE 241020Z 25012KT 9999 FEW020 09/05 Q1009") == 1009);
	CHECK(TimeOfMetar("EGTE 241020Z 25012KT 9999 FEW020 09/05 Q1009") == "10:20" && TimeOfMetar("EGTE NIL").empty());
	CHECK(QnhOfMetar("EGTE 241020Z AUTO 25012KT CAVOK 09/05 Q0987 NOSIG") == 987);
	CHECK(QnhOfMetar("KJFK 241051Z 25012KT 10SM 09/05 A2992") == 0);
	CHECK(QnhOfMetar("EGTE 241020Z Q10") == 0 && QnhOfMetar("EGTE Q////") == 0 && QnhOfMetar("") == 0);
}

static bool IsWind(const char* metar, int direction, int speed, int gust = 0, int from = 0, int to = 0)
{
	const Wind wind = WindOfMetar(metar);
	return wind.known && wind.direction == direction && wind.speed == speed && wind.gust == gust && wind.from == from && wind.to == to;
}

static void TestWind()
{
	// Exeter on the evening of the photographs with the wind display.
	CHECK(IsWind("EGTE 161950Z 17005KT 140V200 CAVOK 19/09 Q1022", 170, 5, 0, 140, 200));
	CHECK(WindOfMetar("EGTE 161950Z 17005KT 140V200 CAVOK 19/09 Q1022").time == "1950Z");
	CHECK(IsWind("METAR EGTE 241020Z AUTO 25012G25KT 9999 09/05 Q1009=", 250, 12, 25));
	CHECK(IsWind("EGTE 241020Z VRB03KT 9999", 0, 3) && IsWind("EGTE 241020Z 00000KT 9999", 0, 0) && IsWind("EGTE 241020Z VRB05G17KT", 0, 5, 17));
	CHECK(IsWind("EGTE 241020Z 36012KT 320V000 9999", 360, 12, 0, 320, 360) && IsWind("EGTE 241020Z 260105GP99KT", 260, 105, 99));
	// No reading, and winds of a forecast, which are not those of now.
	CHECK(!WindOfMetar("EGTE 241020Z /////KT 9999 TEMPO 27025G40KT").known && WindOfMetar("EGTE 241020Z /////KT").time == "1020Z");
	CHECK(IsWind("EGTE 241020Z 25012KT 9999 Q1009 TEMPO 27025G40KT 200V300", 250, 12));
	CHECK(!WindOfMetar("EGTE 241020Z 9999 Q1009 BECMG 27025KT").known && !WindOfMetar("EGTE 241020Z 9999 RMK 27025KT").known);
	for (const char* broken : { "", "KT", " KT ", "25KT", "250KT", "2501KT", "99912KT", "250G25KT", "25012GKT", "ABC12KT", "25012KTS", "P99KT", "Z", "     " })
		CHECK(!WindOfMetar(broken).known);

	MapSet maps;
	maps.airfieldName = "EGTE";
	maps.variation = 1.0;
	Runway runway;
	runway.ident[0] = "08";
	runway.ident[1] = "26";
	runway.threshold[0] = { 50.732064, -3.428006 };
	runway.threshold[1] = { 50.736456, -3.399994 };
	maps.runways.push_back(runway);
	const auto shown = [&](const char* metar, const std::vector<std::string>& arrivals) { return ReadingsOf(WindOfMetar(metar), maps, arrivals); };

	WindReadings readings = shown("EGTE 161950Z 17005KT 140V200 CAVOK", { "26" });
	CHECK(readings.title == "26" && readings.note == "1950Z" && readings.landing && Near(readings.runway, 257.0, 0.5));
	CHECK(readings.fields[0][0] == "140" && readings.fields[0][1].empty() && readings.fields[2][0] == "200" && readings.fields[2][1].empty());
	CHECK(readings.fields[1][0] == "170" && readings.fields[1][1] == "5" && readings.direction == "170" && readings.speed == "5");
	CHECK(readings.fields[3][0] == "H00" && readings.fields[3][1] == "L05" && readings.arrow == 170.0 && readings.from == 140 && readings.to == 200);
	readings = shown("EGTE 161950Z 17005KT 140V200 CAVOK", { "08" });
	CHECK(readings.title == "08" && Near(readings.runway, 77.0, 0.5) && readings.fields[3][1] == "R05");
	readings = shown("EGTE 161950Z 27020G35KT", { "26", "08" });
	CHECK(readings.title == "26" && readings.fields[3][0] == "H19" && readings.fields[3][1] == "R05" && readings.fields[2][1] == "35" && readings.from == -1);
	CHECK(shown("EGTE 161950Z 27020G35KT", { "08" }).fields[3][0] == "T19");

	// Without a runway in use there is no wind along it, and the runway is shown without its end.
	readings = shown("EGTE 161950Z 27020KT", {});
	CHECK(readings.title == "EGTE" && !readings.landing && readings.runway >= 0.0 && readings.fields[3][0].empty() && readings.fields[3][1].empty());
	CHECK(readings.arrow == 270.0 && shown("EGTE 161950Z 27020KT", { "31" }).title == "EGTE");
	readings = shown("EGTE 161950Z VRB03KT", { "26" });
	CHECK(readings.direction == "VRB" && readings.speed == "3" && readings.arrow < 0.0 && readings.fields[3][0].empty());
	readings = shown("EGTE 161950Z 00000KT", { "26" });
	CHECK(readings.direction.empty() && readings.speed == "CALM" && readings.fields[1][1] == "CALM" && readings.arrow < 0.0);
	readings = shown("", { "26" });
	CHECK(readings.title == "26" && readings.note == "NO METAR" && readings.speed.empty() && readings.arrow < 0.0);
	maps.runways.clear();
	CHECK(shown("EGTE 161950Z 27020KT", { "26" }).runway < 0.0);

	// Magnetic, in whole tens, and north is 360.
	maps.variation = 6.0;
	CHECK(shown("EGTE 161950Z 35010KT 300V040", {}).direction == "360" && shown("EGTE 161950Z 35010KT 300V040", {}).fields[2][0] == "050");
	maps.variation = -6.0;
	CHECK(shown("EGTE 161950Z 01010KT", {}).direction == "360" && shown("EGTE 161950Z 36010KT", {}).direction == "350");

	// In the top right corner at first, never off the screen, and in its corner still on another one.
	for (const RECT& screen : { RECT{ 0, 30, 1920, 1080 }, RECT{ 0, 0, 3440, 1333 }, RECT{ 5, 0, 1005, 1500 }, RECT{ 0, 0, 640, 480 }, RECT{ 0, 0, 60, 60 } })
		for (int size : { SMALLEST_INSTRUMENT, 100, LARGEST_INSTRUMENT })
		{
			Settings settings;
			settings.windSize = size;
			RECT place = PlaceOf(Instrument::Wind, screen, settings), inside;
			CHECK(place.right == screen.right && place.top == screen.top && WidthOf(place) >= HeightOf(place));
			for (const POINT& corner : { POINT{ -9000, 9000 }, POINT{ 9000, -9000 }, POINT{ screen.left + 7, screen.top + 3 } })
			{
				MoveInstrument(Instrument::Wind, screen, corner, settings);
				place = PlaceOf(Instrument::Wind, screen, settings);
				CHECK(IntersectRect(&inside, &place, &screen) && EqualRect(&inside, &place));
			}
			CHECK(WidthOf(screen) - WidthOf(place) < 7 || std::abs(place.left - screen.left - 7) <= 1);
		}
	Settings settings;
	MoveInstrument(Instrument::Wind, { 0, 0, 1920, 1080 }, { 5000, 5000 }, settings);
	CHECK(PlaceOf(Instrument::Wind, { 0, 0, 3440, 1333 }, settings).right == 3440 && PlaceOf(Instrument::Wind, { 0, 0, 3440, 1333 }, settings).bottom == 1333);
}

static void TestWeather()
{
	const Weather evening = WeatherOfMetar("EGTE 161950Z 17005KT 140V200 CAVOK 19/09 Q1022");
	CHECK(evening.day == 16 && evening.time == "1950Z" && evening.visibility == 9999 && evening.rvrs.empty() && evening.present == "NSW");
	CHECK(evening.temperature == "19" && evening.dewpoint == "09" && evening.qnh == 1022);
	const Weather fog = WeatherOfMetar("METAR EGTE 280650Z AUTO 02003KT 0400 0200NE R26/0550U R08/P2000 R08L/M0050D -RA BCFG FEW001 OVC002CB M00/M03 Q0998 REDZ=\r\n");
	CHECK(fog.visibility == 400 && fog.rvrs.size() == 3 && fog.present == "-RA BCFG" && fog.temperature == "M00" && fog.dewpoint == "M03" && fog.qnh == 998);
	CHECK(fog.rvrs[0].runway == "26" && fog.rvrs[0].metres == 550 && fog.rvrs[0].limit == 0 && fog.rvrs[0].trend == 'U');
	CHECK(fog.rvrs[1].runway == "08" && fog.rvrs[1].metres == 2000 && fog.rvrs[1].limit == 'P' && fog.rvrs[1].trend == 0);
	CHECK(fog.rvrs[2].runway == "08L" && fog.rvrs[2].metres == 50 && fog.rvrs[2].limit == 'M' && fog.rvrs[2].trend == 'D');
	const Weather varying = WeatherOfMetar("EGTE 280650Z 02003KT 0400 R26/0450V1000N R08/0600V0800/D FG");
	CHECK(varying.rvrs.size() == 2 && varying.rvrs[0].metres == 450 && varying.rvrs[0].trend == 'N' && varying.rvrs[1].metres == 600 && varying.rvrs[1].trend == 'D');
	// The state of a runway, no reading, feet, and things that are broken.
	for (const char* word : { "R26/190195", "R26/19//95", "R26/CLRD70", "R26/////", "R26///////", "R26/1200FT", "R26/055", "R26/0550X", "R26/0550UU", "R26/0450V", "R26/", "R26", "R2/0550",
		"R26X/0550", "R/0550", "R", "RMK26/0550", "/", "//////", "R26/P", "R26/0450V1000/" })
		CHECK(WeatherOfMetar(std::string("EGTE 280650Z 02003KT 0400 ") + word + " FG").rvrs.size() == (std::string(word) == "R26/0450V1000/" ? 1u : 0u));
	// What is forecast, over, or only near does not count.
	CHECK(WeatherOfMetar("EGTE 280650Z 02003KT 9999 VCSH RERA SCT020 09/07 Q0998 TEMPO 0800 +SHRA FG").present == "NSW");
	CHECK(WeatherOfMetar("EGTE 280650Z 02003KT 0800 FG Q0998 BECMG 9999 NSW").visibility == 800);
	CHECK(WeatherOfMetar("EGTE 280650Z 02003KT 0800 Q0998 NOSIG FG").present == "NSW" && WeatherOfMetar("EGTE 280650Z 02003KT 9999 RMK 12/11 R26/0550").temperature.empty());
	CHECK(WeatherOfMetar("EGTE 280650Z AUTO 02003KT 9999 // ////// 09/07 Q0998").present.empty() && WeatherOfMetar("EGTE 280650Z AUTO 02003KT 4000NDV BR").visibility == 4000);
	const Weather broken = WeatherOfMetar("EGTE 280650Z AUTO /////KT //// // ////// ///// Q////");
	CHECK(broken.time == "0650Z" && broken.visibility < 0 && broken.present.empty() && broken.temperature.empty() && broken.dewpoint.empty() && broken.qnh == 0);
	CHECK(WeatherOfMetar("EGTE 280650Z 02003KT 9999 09/// Q0998").temperature == "09" && WeatherOfMetar("EGTE 280650Z 02003KT 9999 09/// Q0998").dewpoint.empty());
	for (const char* odd : { "", " ", "  =  ", "NIL", "EGTE 280650Z NIL=", "12", "999", "Z", "+", "-", "M/", "/M", "R26", "123456Z", "99999999" })
		CHECK(WeatherOfMetar(odd).rvrs.empty() && WeatherOfMetar(odd).temperature.empty() && WeatherOfMetar(odd).present.empty() && WeatherOfMetar(odd).visibility < 0);

	MapSet maps;
	maps.airfieldName = "EGTE";
	maps.qfe = 3;
	Runway runway;
	runway.ident[0] = "08";
	runway.ident[1] = "26";
	maps.runways.push_back(runway);
	PressureReadings pressure = ReadingsOf(evening, maps);
	CHECK(pressure.note == "1950Z" && pressure.fields[0][0] == "19" && pressure.fields[1][0] == "09" && pressure.fields[2][0] == "52");
	CHECK(pressure.fields[0][1] == "1022" && pressure.fields[1][1] == "1019" && pressure.fields[2][1] == "40");
	pressure = ReadingsOf(fog, maps);
	CHECK(pressure.fields[0][0] == "M00" && pressure.fields[2][0] == "80" && pressure.fields[0][1] == "0998" && pressure.fields[1][1] == "0995" && pressure.fields[2][1] == "45");
	CHECK(ReadingsOf(WeatherOfMetar("EGTE 280650Z 9999 09/09"), maps).fields[2][0] == "100" && ReadingsOf(WeatherOfMetar("EGTE 280650Z 9999 09/10"), maps).fields[2][0] == "100");
	pressure = ReadingsOf(WeatherOfMetar("EGTE 280650Z 02003KT 9999 09/// Q////"), maps);
	CHECK(pressure.fields[0][0] == "09" && pressure.fields[1][0].empty() && pressure.fields[2][0].empty() && pressure.fields[0][1].empty() && pressure.fields[1][1].empty() && pressure.fields[2][1].empty());
	maps.qfe = -1;
	CHECK(ReadingsOf(evening, maps).fields[0][1] == "1022" && ReadingsOf(evening, maps).fields[1][1].empty());
	// By the sea it is the same.
	maps.qfe = 0;
	CHECK(ReadingsOf(evening, maps).fields[1][1] == "1022");
	CHECK(QfeOf("3") == 3 && QfeOf(" 12 ") == 12 && QfeOf("0") == 0 && QfeOf("200") == LARGEST_QFE);
	for (const char* wrong : { "", " ", "201", "1013", "99999999999", "-3", "3.5", "3 hPa", "x", "1 2" })
		CHECK(QfeOf(wrong) == -1);
	CHECK(ReadQfe("; QFE:1\nNAME:x\nQFE:3\r\nQFE:7\r\nQFE:x\n") == 7 && ReadQfe("NAME:QFE\n") == -1 && ReadQfe("") == -1);
	CHECK(BuildMapSet("QFE:3\nQFE:0\n", nullptr)->qfe == 0 && BuildMapSet("NAME:x\n", nullptr)->qfe == -1);
	CHECK(BuildMapSet("QFE:1010\n", nullptr)->qfe == -1 && BuildMapSet("QFE:1010\n", nullptr)->problems.size() == 1);
	CHECK(ReadingsOf(Weather(), maps).note == "NO METAR" && ReadingsOf(Weather(), maps).fields[0][0].empty());

	const SYSTEMTIME june = { 2022, 6, 4, 16, 20, 5, 0, 0 };
	const auto is = [](const RvrReadings::Point& point, const char* limit, const char* value, const char* trend)
	{
		return point.limit == limit && point.value == value && point.trend == trend;
	};
	RvrReadings rvr = ReadingsOf(evening, maps, { "26" }, june);
	CHECK(rvr.runway == "26" && rvr.present == "NSW" && rvr.stamp == "19:50:00 16-06-2022");
	for (const RvrReadings::Point& point : rvr.points)
		CHECK(is(point, "ABV", "2000", ""));
	// Touchdown of the one end is the far end of the other, and nothing is said of the middle.
	const Weather both = WeatherOfMetar("EGTE 160650Z 02003KT 0400 R26/0550U R08/0300N FG");
	rvr = ReadingsOf(both, maps, { "26" }, june);
	CHECK(is(rvr.points[0], "", "550", "+") && is(rvr.points[1], "", "/////", "") && is(rvr.points[2], "", "300", "=") && rvr.present == "FG");
	rvr = ReadingsOf(both, maps, { "08", "26" }, june);
	CHECK(rvr.runway == "08" && is(rvr.points[0], "", "300", "=") && is(rvr.points[2], "", "550", "+"));
	rvr = ReadingsOf(both, maps, {}, june);
	CHECK(rvr.runway == "--" && is(rvr.points[0], "", "/////", "") && is(rvr.points[2], "", "/////", "") && ReadingsOf(both, maps, { "31" }, june).runway == "--");
	const auto touchdown = [&](const char* group) { return ReadingsOf(WeatherOfMetar(std::string("EGTE 160650Z 02003KT 0400 ") + group), maps, { "26" }, june).points[0]; };
	CHECK(is(touchdown("R26/P1500U"), "ABV", "1500", "") && is(touchdown("R26/M0050N"), "BLW", "50", "") && is(touchdown("R26/2400D"), "ABV", "2000", "") && is(touchdown("R26/0025"), "BLW", "50", ""));
	CHECK(is(touchdown("R26/0050D"), "", "50", "-") && is(touchdown("R26/2000"), "", "2000", "") && is(touchdown("FG"), "", "/////", ""));
	const auto alone = [&](const char* visibility) { return ReadingsOf(WeatherOfMetar(std::string("EGTE 160650Z 02003KT ") + visibility), maps, { "26" }, june).points[1]; };
	CHECK(is(alone("2000"), "ABV", "2000", "") && is(alone("1900 BR"), "", "/////", "") && is(alone("////"), "", "/////", ""));
	// The month is that of the nearest day of that number.
	const auto stamp = [&](int year, int month, int day, const char* metar) { return ReadingsOf(WeatherOfMetar(metar), maps, {}, SYSTEMTIME{ static_cast<WORD>(year), static_cast<WORD>(month), 0, static_cast<WORD>(day), 0, 5, 0, 0 }).stamp; };
	CHECK(stamp(2023, 1, 1, "EGTE 312350Z 9999") == "23:50:00 31-12-2022" && stamp(2022, 12, 31, "EGTE 010020Z 9999") == "00:20:00 01-01-2023" && stamp(2022, 6, 16, "EGTE 170020Z 9999") == "00:20:00 17-06-2022");
	CHECK(stamp(2022, 6, 16, "") == "NO METAR" && ReadingsOf(Weather(), maps, { "26" }, june).present == "/////");

	// At first they do not overlap, and each is moved by itself.
	for (const RECT& screen : { RECT{ 0, 30, 1920, 1080 }, RECT{ 0, 0, 3440, 1333 }, RECT{ 5, 0, 1005, 1500 } })
	{
		Settings settings;
		RECT places[INSTRUMENT_COUNT], common;
		for (int i = 0; i < INSTRUMENT_COUNT; ++i)
			places[i] = PlaceOf(static_cast<Instrument>(i), screen, settings);
		CHECK(!IntersectRect(&common, &places[0], &places[1]) && !IntersectRect(&common, &places[1], &places[2]) && places[2].bottom == screen.bottom && places[1].right == screen.right);
		MoveInstrument(Instrument::Rvr, screen, { screen.left + 40, screen.top + 50 }, settings);
		const RECT now = PlaceOf(Instrument::Rvr, screen, settings), wind = PlaceOf(Instrument::Wind, screen, settings), other = PlaceOf(Instrument::Pressure, screen, settings);
		CHECK(std::abs(now.left - screen.left - 40) <= 1 && std::abs(now.top - screen.top - 50) <= 1 && EqualRect(&wind, &places[0]) && EqualRect(&other, &places[1]));
	}
}

static std::string ServerFrame(int first, const std::string& payload)
{
	std::string frame(1, static_cast<char>(first));
	if (payload.size() < 126)
		frame += static_cast<char>(payload.size());
	else
		frame += { static_cast<char>(126), static_cast<char>(payload.size() >> 8), static_cast<char>(payload.size() & 0xFF) };
	return frame + payload;
}

static void TestWebSocket()
{
	const std::string brief = "{\"type\":\"kRxBegin\"}", large(3000, 'x');
	const std::string bytes = ServerFrame(0x81, brief) + ServerFrame(0x89, "hi") + ServerFrame(0x81, large)
		+ ServerFrame(0x01, "in ") + ServerFrame(0x8A, "") + ServerFrame(0x80, "two") + ServerFrame(0x88, "");
	// Whatever way the bytes come in.
	for (std::size_t step : { std::size_t(1), std::size_t(7), bytes.size() })
	{
		MessageReader reader;
		std::vector<std::pair<MessageReader::Kind, std::string>> got;
		for (std::size_t at = 0; at < bytes.size(); at += step)
		{
			reader.Feed(bytes.data() + at, std::min(step, bytes.size() - at));
			std::string message;
			for (MessageReader::Kind kind = reader.Next(message); kind != MessageReader::Kind::None; kind = reader.Next(message))
				got.emplace_back(kind, message);
		}
		CHECK(got.size() == 5);
		if (got.size() != 5)
			continue;
		CHECK(got[0].first == MessageReader::Kind::Text && got[0].second == brief);
		CHECK(got[1].first == MessageReader::Kind::Ping && got[1].second == "hi");
		CHECK(got[2].second == large && got[3].second == "in two" && got[4].first == MessageReader::Kind::Close);
	}
	MessageReader broken;
	std::string message;
	broken.Feed("\x81\xFF\0", 3);
	CHECK(broken.Next(message) == MessageReader::Kind::Broken);
	MessageReader huge;
	huge.Feed("\x81\x7F\x7F\xFF\xFF\xFF\xFF\xFF\xFF\xFF", 10);
	CHECK(huge.Next(message) == MessageReader::Kind::Broken);

	const std::string json = "{\"type\" : \"kRxEnd\",\"value\":{\"callsign\":\"AFR001\",\"pFrequencyHz\":123000000,\"activeTransmitters\":[\"BAW1\"]}}";
	CHECK(TextValue(json, "type") == "kRxEnd" && TextValue(json, "callsign") == "AFR001");
	CHECK(TextValue(json, "pFrequencyHz").empty() && TextValue(json, "missing").empty() && TextValue("\"type\":\"x", "type").empty());
}

static bool Mentions(const std::vector<Alert>& alerts, const char* text)
{
	for (const Alert& alert : alerts)
		if (alert.text.find(text) != std::string::npos)
			return true;
	return false;
}

static void TestAlerts()
{
	Settings settings;
	Status status;
	status.connected = status.sectorFound = true;
	Traffic traffic(3);
	for (Target& target : traffic)
		target.secondary = true;
	traffic[0].squawk = "0401";
	traffic[1].squawk = "7000";
	traffic[2].squawk = "7000";
	CHECK(FindAlerts(settings, status, nullptr, traffic).empty());
	traffic[1].squawk = "0401";
	traffic[2].squawk = "7600";
	traffic[2].callsign = "BEE1";
	status.connected = false;
	settings.df = true;
	MapSet maps;
	maps.codes = { { 201, 257 }, { 401, 450 } };
	const std::vector<Alert> alerts = FindAlerts(settings, status, &maps, traffic);
	CHECK(alerts.size() == 4 && alerts[0].warning && alerts[0].text == "Warning - RADIO FAIL BEE1");
	CHECK(Mentions(alerts, "Duplicate Code 0401") && Mentions(alerts, "Network Failed") && Mentions(alerts, "DF Failed"));
	// The codes are those of the airport.
	maps.codes = { { 201, 257 } };
	CHECK(!Mentions(FindAlerts(settings, status, &maps, traffic), "Duplicate"));
	traffic[0].squawk = traffic[1].squawk = "0257";
	CHECK(Mentions(FindAlerts(settings, status, &maps, traffic), "Duplicate Code 0257"));
	maps.codes = { { 5050, 5067 } };
	traffic[0].squawk = traffic[1].squawk = "5050";
	CHECK(Mentions(FindAlerts(settings, status, &maps, traffic), "Duplicate Code 5050"));
	status.sectorFound = false;
	CHECK(Mentions(FindAlerts(settings, status, nullptr, traffic), "No Sector File"));
	status.loading = true;
	CHECK(!Mentions(FindAlerts(settings, status, nullptr, traffic), "No Sector File"));
}

static void TestPicking()
{
	const View view(EXETER, { 100.0, 100.0 }, 10.0);
	Traffic traffic(3);
	traffic[0].callsign = "NEAR";
	traffic[0].position = Destination(EXETER, 90.0, 0.5);
	traffic[1].callsign = "NEARER";
	traffic[1].position = Destination(EXETER, 0.0, 0.2);
	traffic[2].callsign = "NOWHERE";		// seen by no radar, so not on the screen
	traffic[2].position = EXETER;
	traffic[0].secondary = traffic[1].primary = true;
	Settings settings;
	CHECK(TargetAt(traffic, settings, view, { 100, 100 }, 12.0) == "NEARER");
	settings.primary = false;
	CHECK(TargetAt(traffic, settings, view, { 100, 100 }, 12.0) == "NEAR");
	CHECK(TargetAt(traffic, settings, view, { 100, 100 }, 3.0).empty());
	settings.codes[0].out = true;
	CHECK(TargetAt(traffic, settings, view, { 100, 100 }, 12.0).empty());
}

static void TestUpdates()
{
	CHECK(UpdateCheck::VersionIn("https://github.com/compunutter/ESRDS1600/releases/tag/v1.10.2") == "1.10.2");
	for (const char* wrong : { "", "https://github.com/login", "https://github.com/x/releases", "/releases/tag/v", "/releases/tag/v0.5", "/releases/tag/v0.5.0-beta",
		"/releases/tag/v0.5.0.1", "/releases/tag/v0.5.0/x", "/releases/tag/v0.-5.0", "/releases/tag/v 0.5.0", "/releases/tag/v0.5.00000" })
		CHECK(UpdateCheck::VersionIn(wrong).empty());
	CHECK(UpdateCheck::IsNewer("0.10.0", "0.9.9") && UpdateCheck::IsNewer("1.0.0", "0.9.9") && UpdateCheck::IsNewer("0.5.1", "0.5.0"));
	CHECK(!UpdateCheck::IsNewer("0.5.0", "0.5.0") && !UpdateCheck::IsNewer("0.4.9", "0.5.0") && !UpdateCheck::IsNewer("", "0.5.0") && !UpdateCheck::IsNewer("0.5.0", ""));
	CHECK(!UpdateCheck::IsNewer(VERSION, VERSION) && UpdateCheck::IsNewer(VERSION, "0.4.1"));
	UpdateCheck check;
	std::string version = "as it was";
	CHECK(!check.Finished(version) && version == "as it was");
}

static void TestAirportNames()
{
	CHECK(IsAirportCode("EGDY") && !IsAirportCode("egdy") && !IsAirportCode("EGD") && !IsAirportCode("EGDYY") && !IsAirportCode("EG1Y") && !IsAirportCode(""));
	// The files of Exeter keep the names that they had when it was the only airport.
	CHECK(MapFileOf("EGTE") == "ESRDS1600_Maps.txt" && ChangesFileOf("EGTE") == "ESRDS1600_MyMaps.txt");
	CHECK(MapFileOf("EGDY") == "ESRDS1600_EGDY.txt" && ChangesFileOf("EGDY") == "ESRDS1600_EGDY_MyMaps.txt");
	CHECK(AirportOfFile("C:\\x\\ESRDS1600_EGDY.txt") == "EGDY" && AirportOfFile("esrds1600_egmc.TXT") == "EGMC" && AirportOfFile("ESRDS1600_Maps.txt") == "EGTE");
	for (const char* other : { "ESRDS1600_MyMaps.txt", "ESRDS1600_EGDY_MyMaps.txt", "ESRDS1600_EGDY.txt.bak", "ESRDS1600_.txt", "EGDY.txt", "ESRDS1600_12AB.txt", "" })
		CHECK(AirportOfFile(other).empty());
	// From when the plugin had another name.
	CHECK(NewNameOf("ESExeter_MyMaps.txt") == "ESRDS1600_MyMaps.txt" && NewNameOf("C:\\x\\esexeter_maps.TXT") == "ESRDS1600_Maps.txt");
	CHECK(NewNameOf("ESExeter_EGDY.txt") == "ESRDS1600_EGDY.txt" && NewNameOf("ESExeter_EGDY_MyMaps.txt") == "ESRDS1600_EGDY_MyMaps.txt");
	for (const char* other : { "ESExeter_Blank.txt", "ESExeter_EGDY.txt.bak", "ESExeter_Maps - Copy.txt", "ESExeter_Maps_MyMaps.txt", "ESExeter_", "ESExeter.dll", "ESRDS1600_EGDY.txt", "" })
		CHECK(NewNameOf(other).empty());
	CHECK(NameIn("; NAME:no\r\nCOLOUR:x:1:2:3\r\nNAME: Yeovilton \r\n", "EGDY") == "Yeovilton" && NameIn("RADAR:1:2:3\n", "EGDY") == "EGDY");
	CHECK(FillIn("NAME:{ICAO}\nRADAR:{ICAO}:60\n{ICAO}", "EGHH") == "NAME:EGHH\nRADAR:EGHH:60\nEGHH" && FillIn("", "EGHH").empty());

	const std::vector<AirportName> airports = { { "EGDY", "Yeovilton" }, { "EGMC", "Southend" }, { "EGTE", "Exeter" } };
	CHECK(AirportOfProfile("C:\\EuroScope\\UK\\Military\\EGDY_RDS1600.prf", airports) == "EGDY");
	CHECK(AirportOfProfile("C:\\EuroScope\\UK\\Exeter\\Exeter_RDS1600.prf", airports) == "EGTE");
	CHECK(AirportOfProfile("southend radar.prf", airports) == "EGMC" && AirportOfProfile("My EGMC.prf", airports) == "EGMC");
	// Only as a word of its own, and only the name of the file.
	CHECK(AirportOfProfile("Exeters.prf", airports).empty() && AirportOfProfile("XEGDY.prf", airports).empty());
	CHECK(AirportOfProfile("C:\\EGDY\\Military APC.prf", airports).empty() && AirportOfProfile("", airports).empty() && AirportOfProfile("EGDY.prf", {}).empty());
}

// What there is in a map file for other airports than Exeter.
static void TestSite()
{
	SectorData sector;
	const auto square = [](double lat, double lon, double size, bool turned)
	{
		std::vector<GeoPoint> corners = { { lat, lon }, { lat + size, lon }, { lat + size, lon + size }, { lat, lon + size } };
		if (turned)
			std::reverse(corners.begin(), corners.end());
		LineGroup lines;
		for (std::size_t i = 0; i < corners.size(); ++i)
			lines.push_back({ corners[i], corners[(i + 1) % corners.size()] });
		return lines;
	};
	sector.lines["AIRSPACE:One CTA"] = square(51.0, -2.0, 0.5, false);
	sector.lines["AIRSPACE:Two CTA"] = square(51.2, -2.2, 0.5, true);
	// Out of order, one of them the other way round, and open at the end.
	LineGroup mixed = square(50.5, -2.0, 0.2, false);
	mixed.pop_back();
	std::swap(mixed[0], mixed[2]);
	std::swap(mixed[1].from, mixed[1].to);
	sector.lines["AIRSPACE:Mixed"] = mixed;
	sector.lines["AIRSPACE:Far CTA"] = square(40.0, 20.0, 0.5, false);
	sector.runways["EGXX"] = { { { "04", "22" }, { { 51.0, -2.02 }, { 51.02, -2.0 } } }, { { "08", "26" }, { { 51.01, -2.03 }, { 51.01, -1.99 } } } };
	sector.points["EGXX"] = { 51.01, -2.01 };

	const std::string start = "COLOUR:a:1:2:3\nCOLOUR:b:4:5:6\nNAME:Somewhere\nRADAR:EGXX:60\nAIRFIELD:EGXX\nRUNWAY:26\nTRANSITION:6000:0\nCODES:0201:0257\nCODES:5050:5067\n"
		"CHANNEL:PRIMARY:Watchman\nCHANNEL:SSR:Selex\nRINGS:DASH:NUMBERED\nSET:Range:20\nSET:Panel:2\nLAYER:one\n";
	const std::shared_ptr<const MapSet> maps = BuildMapSet(start
		+ "FILL:AIRSPACE:One CTA|Two CTA:a:50\nFILL:AIRSPACE:Mixed:b:100\nFILL:AIRSPACE:Far CTA:b:100\nSHAPE:a:40:Triangle:51.0,-2.0:51.1,-2.0:51.0,-1.9\nDISC:b:30:Round:51.0,-2.0:3\n"
		"CIRCLE:a:SOLID:1:Ring:51.0,-2.0:5\nCIRCLE:a:DOT:2:Part:51.0,-2.0:5:350:30\nLINES:AIRSPACE:* CTA:a:DOT:1\nMARK:LARGE:51.0:-2.0:1800:a\nMARK:TEXT:51.0:-2.0:small:a\n"
		"RUNWAYS:EGXX:b\nCENTRELINE:EGXX:10:a:5\nAREA:AIRSPACE:One CTA:a:ONE:45\nMAP:1:ALL:one\n", &sector);
	CHECK(maps->problems.empty());
	CHECK(maps->title == "Somewhere" && maps->located && Near(maps->radar.lat, 51.01, 1e-6) && maps->radarRange == 60.0);
	CHECK(maps->runways.size() == 2 && maps->runways[0].ident[0] == "08");
	CHECK(maps->transitionAltitude == 6000 && maps->transitionLayer == 0 && maps->primaryChannel == "Watchman" && maps->ssrChannel == "Selex");
	CHECK(maps->codes == (std::vector<std::pair<int, int>>{ { 201, 257 }, { 5050, 5067 } }));
	CHECK(maps->ringStyle == LineStyle::ShortDash && maps->ringNumbers && maps->usual.size() == 2);
	const std::vector<MapFill>& fills = maps->layers.at(0).fills;
	CHECK(fills.size() == 4 && fills[0].rings.size() == 2 && fills[0].percent == 50 && fills[1].rings.size() == 1 && fills[3].percent == 30);
	const auto area = [](const std::vector<GeoPoint>& ring)
	{
		double sum = 0.0;
		for (std::size_t i = 0; i < ring.size(); ++i)
			sum += (ring[i].lon - ring[0].lon) * (ring[(i + 1) % ring.size()].lat - ring[0].lat) - (ring[(i + 1) % ring.size()].lon - ring[0].lon) * (ring[i].lat - ring[0].lat);
		return sum / 2.0;
	};
	// The same way round, and with the whole of the area although the lines were mixed.
	CHECK(Near(area(fills[0].rings[0]), 0.25, 1e-9) && Near(area(fills[0].rings[1]), 0.25, 1e-9) && Near(area(fills[1].rings[0]), 0.04, 1e-9));
	for (const GeoPoint& edge : fills[3].rings[0])
		CHECK(Near(DistanceNm({ 51.0, -2.0 }, edge), 3.0, 0.01));
	const std::vector<MapLine>& lines = maps->layers.at(0).lines;
	const GeoPoint middle = { 51.0, -2.0 };
	CHECK(Near(DistanceNm(lines[0].points.front(), lines[0].points.back()), 0.0, 0.001) && Near(DistanceNm(middle, lines[0].points[9]), 5.0, 0.01));
	CHECK(lines[1].width == 2 && Near(Bearing(middle, lines[1].points.front()), 350.0, 0.1) && Near(Bearing(middle, lines[1].points.back()), 30.0, 0.1));
	CHECK(maps->layers[0].marks.size() == 2 && maps->layers[0].marks[0].style == TextStyle::Large && maps->layers[0].marks[0].symbol == Symbol::None && maps->layers[0].marks[1].text == "small");
	CHECK(maps->layers[0].areas.size() == 1 && maps->layers[0].areas[0].percent == 45);
	// Each can be ticked in the map editor by its own name.
	for (const char* item : { "One CTA, Two CTA (filled)", "Triangle (filled)", "Round (filled)", "Ring", "Part", "EGXX runways" })
		CHECK(std::any_of(maps->items.begin(), maps->items.end(), [&](const MapItem& one) { return one.label == item; }));

	// The usual settings of a new display, and those that stay when the display goes to another airport.
	Console console;
	console.SetMaps(maps.get());
	CHECK(console.Usual().range == 20.0 && console.Usual().panel == PanelPlace::Box && console.Usual().map == Settings().map);
	console.settings.labelText = 130;
	console.settings.range = 77.0;
	console.settings.panel = PanelPlace::Right;
	console.settings.qnh = 1003;
	console.menuOpen = true;
	console.StartAgain();
	CHECK(console.settings.labelText == 130 && console.settings.range == 20.0 && console.settings.panel == PanelPlace::Box && console.settings.qnh == 0 && !console.menuOpen);

	// What is wrong is said, and the rest is there.
	for (const char* wrong : { "RUNWAY:19", "SET:Nothing:1", "CODES:1", "CHANNEL:OTHER:x", "RINGS:DASH", "TRANSITION:3000" })
		CHECK(BuildMapSet(start.substr(0, start.find("LAYER:")) + wrong + "\nLAYER:one\nMAP:1:ALL:one\n", &sector)->problems.size() == 1);
	for (const char* wrong : { "FILL:AIRSPACE:Three CTA:a:50", "FILL:AIRSPACE:One CTA|Three CTA:a:50", "DISC:a:50:Round:51.0:3", "SHAPE:a:50:x:51,-2:rubbish:51,-3", "CIRCLE:a:DOT:1:x:51:5", "RUNWAYS:EGYY:a" })
		CHECK(BuildMapSet(start + wrong + "\nMAP:1:ALL:one\n", &sector)->problems.size() == 1);

	CHECK(BuildMapSet(start + "IFANY:LINES:AIRSPACE:Three*:a:SOLID:1\nIFANY:FILL:AIRSPACE:Three CTA:a:50\nIFANY:LINES:AIRSPACE:One*:a:SOLID:1\nMAP:1:ALL:one\n", &sector)->problems.empty());
	CHECK(BuildMapSet(start + "IFANY:LINES:AIRSPACE:One*:a:SOLID:1\nMAP:1:ALL:one\n", &sector)->layers[0].lines.size() == 1);

	// Before the sector file is read it is not known where the radar is, unless the file says so.
	CHECK(!BuildMapSet(start, nullptr)->located && BuildMapSet("RADAR:50.7:-3.4:60\n", nullptr)->located);
	// A map file of Exeter from before there were other airports.
	const std::shared_ptr<const MapSet> old = BuildMapSet("RADAR:50.730280:-3.417222:60\nAIRFIELD:EGTE\nQFE:3\n", nullptr);
	CHECK(old->title == "Exeter" && old->codes == (std::vector<std::pair<int, int>>{ { 401, 450 } }) && old->ssrChannel == "Burrington3A" && old->primaryChannel == "Radar 1");
	CHECK(old->transitionAltitude == 3000 && old->transitionLayer == 1000 && old->ringStyle == LineStyle::Dot && !old->ringNumbers && old->usual.empty());
}

static void TestTransition()
{
	// The table in the Exeter vMATS, for every pressure in it.
	for (int qnh = 941; qnh <= 1060; ++qnh)
	{
		const int level = qnh >= 1050 ? 30 : qnh >= 1032 ? 35 : qnh >= 1014 ? 40 : qnh >= 995 ? 45 : qnh >= 977 ? 50 : qnh >= 959 ? 55 : 60;
		CHECK(TransitionLevel(qnh) == level);
	}
	CHECK(TransitionLevel(0) == 0 && TransitionLevel(0, 6000, 0) == 0);
	// Southend in the photograph.
	CHECK(TransitionLevel(1019, 6000, 0) == 60 && TransitionLevel(1012, 6000, 0) == 65 && TransitionLevel(1050, 6000, 0) == 60);
	CHECK(LevelText(3500, 1013) == "035" && LevelText(3500, 1013, 6000) == "A35" && LevelText(6500, 1013, 6000) == "065");
}

// Every place that the panel can be in, in windows of many sizes.
static void TestPanelPlaces()
{
	const auto inside = [](const RECT& inner, const RECT& outer)
	{
		return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right && inner.bottom <= outer.bottom;
	};
	const auto common = [](const RECT& one, const RECT& other) { RECT both; return IntersectRect(&both, &one, &other) != 0; };
	for (const SIZE size : { SIZE{ 1920, 1080 }, SIZE{ 1280, 1024 }, SIZE{ 1599, 792 }, SIZE{ 2560, 1440 }, SIZE{ 3840, 2160 }, SIZE{ 1080, 1920 }, SIZE{ 900, 700 } })
		for (int text : { 100, 150, 200 })
		{
			const RECT screen = { 0, 28, size.cx, 28 + size.cy };
			Settings settings;
			settings.panelText = text;
			const Layout left = MakeLayout(screen, settings);
			settings.panel = PanelPlace::Right;
			const Layout right = MakeLayout(screen, settings);
			CHECK(WidthOf(left.panel) == WidthOf(right.panel) && HeightOf(left.panel) == HeightOf(right.panel) && left.text == right.text);
			CHECK(left.tall || (left.panel.left == 0 && right.panel.right == size.cx));
			CHECK(inside(right.menu, right.panel) && inside(right.inset, right.panel) && inside(right.status, right.panel) && right.Pieces().size() == 1);
			CHECK(left.Centre().x == right.Centre().x && left.Radius() == right.Radius());
			settings.panel = PanelPlace::Box;
			settings.insetPlace = InsetPlace::ModeS;
			const Layout box = MakeLayout(screen, settings), open = MakeLayout(screen, settings, true);
			CHECK(box.box && box.panel.right == size.cx && box.panel.bottom == 28 + size.cy && box.inset.left == 0 && box.inset.top == 28);
			CHECK(box.Pieces().size() == 2 && open.Pieces().size() == 4 && WidthOf(box.menu) == 0);
			CHECK(inside(open.menu, screen) && inside(open.prompt, screen) && open.menu.bottom == open.panel.top && open.prompt.bottom == open.menu.top);
			CHECK(!common(box.panel, box.inset) && inside(box.message, box.panel) && inside(box.flags[FLAG_COUNT - 1], box.panel));
			for (const RECT& cell : open.cells)
				CHECK(inside(cell, open.menu) && WidthOf(cell) > 40 && HeightOf(cell) > 25);
			const POINT middle = { (open.menu.left + open.menu.right) / 2, (open.menu.top + open.menu.bottom) / 2 };
			CHECK(open.IsOnPanel(middle) && !box.IsOnPanel(middle) && open.TouchesPanel(open.menu) && !box.TouchesPanel(open.cells[5]));
			settings.insetPlace = InsetPlace::Nothing;
			CHECK(MakeLayout(screen, settings).Pieces().size() == 1);
		}
}

// How far a place is from the nearest of these lines, in nm.
static double DistanceTo(const GeoPoint& place, const std::vector<const MapLine*>& lines, const MapLine* except)
{
	double nearest = 1e9;
	const double wide = std::cos(place.lat * RADIAN) * 60.0;
	const auto flat = [&](const GeoPoint& point) { return Point{ (point.lon - place.lon) * wide, (point.lat - place.lat) * 60.0 }; };
	for (const MapLine* line : lines)
		for (std::size_t i = 0; line != except && i + 1 < line->points.size(); ++i)
		{
			const Point from = flat(line->points[i]), to = flat(line->points[i + 1]);
			const double x = to.x - from.x, y = to.y - from.y, square = x * x + y * y;
			const double along = square == 0.0 ? 0.0 : std::clamp(-(from.x * x + from.y * y) / square, 0.0, 1.0);
			nearest = std::min(nearest, std::hypot(from.x + along * x, from.y + along * y));
		}
	return nearest;
}

// The minimum altitudes of Yeovilton are fine lines without a gap: each ends on another one. The heights are
// those in bold type on the chart, each clear of the lines round its area.
static void TestYeovilton(const MapSet& maps)
{
	std::vector<const MapLine*> lines;
	std::vector<const MapMark*> heights;
	std::size_t first = 0;
	for (const char* name : { "smaa", "smaamore" })
	{
		const auto layer = std::find_if(maps.layers.begin(), maps.layers.end(), [&](const MapLayer& one) { return one.name == name; });
		CHECK(layer != maps.layers.end());
		if (layer == maps.layers.end())
			return;
		for (const MapLine& line : layer->lines)
			lines.push_back(&line);
		for (const MapMark& mark : layer->marks)
			heights.push_back(&mark);
		for (std::size_t i = first; i < lines.size(); ++i)
		{
			CHECK(lines[i]->width == 1 && lines[i]->style == LineStyle::Solid && lines[i]->points.size() > 1);
			if (DistanceNm(lines[i]->points.front(), lines[i]->points.back()) < 0.001)
				continue;		// a whole circle
			for (const GeoPoint& end : { lines[i]->points.front(), lines[i]->points.back() })
			{
				const double gap = DistanceTo(end, lines, lines[i]);
				CHECK(gap < 0.01);
				if (gap >= 0.01)
					std::printf("a gap of %.3f nm at %.4f, %.4f\n", gap, end.lat, end.lon);
			}
			// No corner shows in the circles.
			for (std::size_t j = 0; lines[i]->points.size() > 8 && j + 1 < lines[i]->points.size(); ++j)
				CHECK(DistanceNm(lines[i]->points[j], lines[i]->points[j + 1]) < 0.71);
		}
		first = lines.size();
	}
	CHECK(first > 28);
	std::vector<std::string> texts;
	for (const MapMark* height : heights)
	{
		texts.push_back(height->text);
		CHECK(height->symbol == Symbol::None && height->style == TextStyle::Large && DistanceTo(height->position, lines, nullptr) > 1.4);
	}
	std::sort(texts.begin(), texts.end());
	CHECK(texts == std::vector<std::string>({ "1800", "2100", "2100", "2200", "2200", "2300", "2600", "2800", "2800", "3000" }));
	// Which of them is the nearest to a place, and how far that is.
	const auto at = [&](double bearing, double distance, const char* text)
	{
		const GeoPoint place = Destination(maps.airfield, bearing, distance);
		const auto nearest = std::min_element(heights.begin(), heights.end(), [&](const MapMark* one, const MapMark* other)
			{ return DistanceNm(place, one->position) < DistanceNm(place, other->position); });
		return nearest != heights.end() && (*nearest)->text == text && DistanceNm(place, (*nearest)->position) < 1.5;
	};
	CHECK(at(345, 5, "1800") && at(323, 11.5, "2100") && at(3, 13.7, "3000") && at(22, 13, "2300") && at(351, 18.4, "2200") && at(127, 15.8, "2200"));
	CHECK(at(112, 25, "2100") && at(260, 25.6, "2600") && at(339, 37.4, "2800") && at(282, 35.4, "2800"));
	// The first two maps have all of them.
	for (int number : { 1, 2 })
		for (const char* name : { "smaa", "smaamore" })
		{
			const VideoMap* map = maps.Find(number);
			CHECK(map != nullptr && std::any_of(map->layers.begin(), map->layers.end(), [&](std::size_t layer) { return maps.layers[layer].name == name; }));
		}
}

// The map file of each airport that came with the plugin, and the one for all others.
static void TestAirportFile(const std::string& folder, const std::string& airport, const SectorData* sector, bool blank = false)
{
	std::string definitions;
	CHECK(ReadWholeFile(folder + "\\" + (blank ? "ESRDS1600_Blank.txt" : MapFileOf(airport)), definitions));
	if (blank)
		definitions = FillIn(definitions, airport);
	const std::shared_ptr<const MapSet> maps = BuildMapSet(definitions, sector);
	for (const std::string& problem : maps->problems)
		std::printf("%s: %s\n", airport.c_str(), problem.c_str());
	CHECK(maps->problems.empty() && maps->airfieldName == airport && maps->located && !maps->runways.empty() && !maps->maps.empty());
	CHECK(maps->title == NameIn(definitions, airport) && (blank || !maps->codes.empty()));
	CHECK(maps->qfe == (blank ? -1 : airport == "EGTE" ? 3 : airport == "EGDY" ? 2 : -1));
	if (airport == "EGDY" && !blank)
		TestYeovilton(*maps);
	Console console;
	console.SetMaps(maps.get());
	CHECK(maps->Find(console.Usual().map) != nullptr);
	// All that is drawn has a colour, or white would come of it.
	for (const char* name : { "background", "panel_line", "panel_dim", "panel_text", "panel_data", "panel_value", "flag_on", "caution", "warning", "compass", "compass_text",
		"ring", "ssr", "vector", "paint", "paint_edge", "trail", "bearing", "df", "cursor", "coast", "airway", "cta", "base", "danger", "danger_active", "zone", "smaa",
		"centreline", "fix", "fix_minor", "approach", "place" })
		CHECK(maps->colors.count(name) == 1);
	// The fixes of a runway are chosen on the display.
	std::vector<bool> used;
	for (const MapLayer& layer : maps->layers)
		used.push_back(!layer.runway.empty());
	for (const VideoMap& map : maps->maps)
		for (std::size_t layer : map.layers)
			used[layer] = true;
	CHECK(std::find(used.begin(), used.end(), false) == used.end());
	if (airport != FIRST_AIRPORT)
		TestAllEdits(definitions, sector, 100);
}

int main(int count, char** arguments)
{
	char folder[MAX_PATH];
	GetTempPathA(MAX_PATH, folder);
	const std::string scratch = std::string(folder) + "ESRDS1600Tests";
	CreateDirectoryA(scratch.c_str(), NULL);

	TestGeo();
	TestView();
	TestLayout();
	TestSettingsWindow();
	TestCursor();
	TestMaps(scratch);
	TestMapEdit(scratch);
	TestFindSector(scratch);
	TestSettings();
	TestConsole();
	TestRnp();
	TestCommands();
	TestCodeFilters();
	TestFilterPage();
	TestLabels();
	TestMetar();
	TestWind();
	TestWeather();
	TestWebSocket();
	TestAlerts();
	TestPicking();
	TestUpdates();
	TestAirportNames();
	TestSite();
	TestTransition();
	TestPanelPlaces();

	if (count > 2)
	{
		// Everything the real map file names has to be in the real sector file.
		const std::shared_ptr<const SectorData> sector = LoadSector(arguments[1]);
		std::string definitions;
		CHECK(sector != nullptr && ReadWholeFile(arguments[2], definitions));
		const std::shared_ptr<const MapSet> maps = BuildMapSet(definitions, sector.get());
		for (const std::string& problem : maps->problems)
			std::printf("%s\n", problem.c_str());
		CHECK(maps->problems.empty());
		TestAllEdits(definitions, sector.get());
		const std::string folder = DirectoryOf(arguments[2]);
		for (const char* airport : { "EGTE", "EGDY", "EGMC", "EGNV" })
			TestAirportFile(folder, airport, sector.get());
		for (const char* airport : { "EGHH", "EGPE", "EGJJ" })
			TestAirportFile(folder, airport, sector.get(), true);
		CHECK(maps->Find(4) != nullptr && maps->Find(4)->name == "STD 40 MILE PLUS");
		CHECK(maps->qfe == 3 && maps->airfieldName == "EGTE" && Near(maps->airfield.lat, EXETER.lat, 1e-4));
		std::size_t used = 0;
		for (std::size_t i = 0; i < maps->layers.size(); ++i)
			for (const VideoMap& map : maps->maps)
				if (std::find(map.layers.begin(), map.layers.end(), i) != map.layers.end()
					|| std::find(map.approaches.begin(), map.approaches.end(), i) != map.approaches.end())
				{
					++used;
					break;
				}
		CHECK(used == maps->layers.size());
		// The fixes of both runways, on the maps that have them.
		CHECK(maps->approaches == std::vector<std::string>({ "08", "26" }));
		for (int number : { 4, 5 })
			CHECK(maps->Find(number)->approaches.size() == 2);
		for (const MapLayer& layer : maps->layers)
			CHECK(layer.runway.empty() || layer.marks.size() == 5);
		// All bases of airspace nearby, on the three maps with most airspace. Berry Head CTA 2 is with the airway.
		const auto layer = [&](const char* name) { return std::find_if(maps->layers.begin(), maps->layers.end(), [&](const MapLayer& one) { return one.name == name; }); };
		const auto isOn = [&](const VideoMap& map, const char* name)
		{
			return std::find(map.layers.begin(), map.layers.end(), static_cast<std::size_t>(layer(name) - maps->layers.begin())) != map.layers.end();
		};
		std::size_t bases = 0;
		for (const auto& group : sector->freeText)
			if (group.first.find("Airspace Bases") != std::string::npos)
				bases += std::count_if(group.second.begin(), group.second.end(), [&](const auto& text) { return DistanceNm(maps->airfield, text.second) < 150.0; });
		CHECK(layer("bases") != maps->layers.end() && bases > 100 && layer("bases")->marks.size() == bases);
		CHECK(std::count_if(layer("bases")->marks.begin(), layer("bases")->marks.end(), [](const MapMark& mark) { return mark.text == "FL105*"; }) == 2);
		for (const VideoMap& map : maps->maps)
			CHECK(isOn(map, "bases") == (map.number == 4 || map.number == 5 || map.number == 9));
		const std::vector<MapLine>& airway = layer("airways")->lines;
		CHECK(std::any_of(airway.begin(), airway.end(), [](const MapLine& line)
		{
			return Near(line.northEast.lat, 51.25139, 1e-4) && Near(line.northEast.lon, -2.89306, 1e-4) && Near(line.southWest.lon, -3.30611, 1e-4);
		}));
		// The airspace east of Exeter is only on map 4. The long line does not follow the AIRAC cycle, so
		// its corners have to be compared: it is an edge of the West CTA, then one of the Southern CTA.
		const auto east = std::find_if(maps->layers.begin(), maps->layers.end(), [](const MapLayer& layer) { return layer.name == "east"; });
		CHECK(east != maps->layers.end() && east->lines.size() > 1 && east->lines[0].points.size() == 3);
		for (const VideoMap& map : maps->maps)
			CHECK((std::find(map.layers.begin(), map.layers.end(), east - maps->layers.begin()) != map.layers.end()) == (map.number == 4));
		const char* const owners[] = { "AIRSPACE:West CTA", "AIRSPACE:Southern CTA" };
		for (int i = 0; i < 2; ++i)
		{
			const GeoPoint from = east->lines[0].points[i], to = east->lines[0].points[i + 1];
			const LineGroup& edges = sector->lines.at(owners[i]);
			CHECK(std::any_of(edges.begin(), edges.end(), [&](const Segment& edge)
			{
				return Near(edge.from.lat, from.lat, 1e-4) && Near(edge.from.lon, from.lon, 1e-4)
					&& Near(edge.to.lat, to.lat, 1e-4) && Near(edge.to.lon, to.lon, 1e-4);
			}));
		}
	}
	std::printf("%d checks, %d failed\n", g_Checked, g_Failed);
	return g_Failed == 0 ? 0 : 1;
}
