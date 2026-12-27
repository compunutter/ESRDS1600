#pragma once

#include "Alerts.hpp"
#include "Console.hpp"
#include "Instruments.hpp"
#include "Label.hpp"
#include "Layout.hpp"
#include "MapSet.hpp"
#include "SettingsWindow.hpp"
#include "Traffic.hpp"
#include "View.hpp"

#include <windows.h>

#include <string>
#include <vector>

namespace ESRDS1600
{

// What one picture is made from.
struct Frame
{
	const MapSet* maps = nullptr;
	const Console* console = nullptr;
	const SettingsWindow* window = nullptr;		// may be left out
	const Traffic* traffic = nullptr;
	Status status;
	Layout layout;
	View view;
	SYSTEMTIME time = {};			// UTC
	bool hasPointer = false;		// the mouse is over the map
	POINT pointer = {};
	std::string under;				// the aircraft at the mouse
	bool onMenu = false;			// the mouse is over the buttons
	Instrument stack[INSTRUMENT_COUNT] = { Instrument::Wind, Instrument::Pressure, Instrument::Rvr };		// the last is on top
	bool blink = false;				// changes every second
	std::vector<std::string> transmitting;
};

// Where something that can be clicked was drawn.
struct Hit
{
	enum class Part { Plot, Label, Level, Speed } part = Part::Plot;
	std::string callsign;
	RECT area = {};
	bool inset = false;
};

// How far the area of a label reaches past its text to the left and right.
const int LABEL_MARGIN = 2;

// Nautical miles from the centre of the map to its nearest edge.
double MeasureRange(const View& view, const Layout& layout);

View InsetView(const Settings& settings, const MapSet& maps, const RECT& area);

// The aircraft nearest to a point on the screen, or nothing within reach.
std::string TargetAt(const Traffic& traffic, const Settings& settings, const View& view, POINT point, double reach);

// A bitmap that keeps the part of the picture that seldom changes.
class PictureCache
{
public:
	PictureCache() = default;
	~PictureCache() { Drop(); }
	PictureCache(const PictureCache&) = delete;
	PictureCache& operator=(const PictureCache&) = delete;

	// True when the picture has to be drawn again.
	bool Prepare(HDC screen, const RECT& area, const MapSet* maps, const View& view, const std::vector<double>& settings);
	HDC Context() const { return m_Context; }
	void Drop();

private:
	HDC m_Context = NULL;
	HBITMAP m_Bitmap = NULL;
	HGDIOBJ m_Previous = NULL;
	RECT m_Area = {};
	const MapSet* m_Maps = nullptr;
	View m_View;
	std::vector<double> m_Settings;
	bool m_Drawn = false;
};

class Painter
{
public:
	Painter() = default;
	~Painter();
	Painter(const Painter&) = delete;
	Painter& operator=(const Painter&) = delete;

	void Paint(HDC context, const Frame& frame);

	// From the last picture.
	const std::vector<Hit>& Hits() const { return m_Hits; }

private:
	enum Font { NameFont, NameBoldFont, CompassFont, MapBoldFont, MapLargeFont, LabelFont, PanelFont, PanelBoldFont, QnhFont, CursorFont, EntryFont,
		ButtonFont, WindowFont, WindowBoldFont, FilterFont, PageFont, FONT_COUNT };

	struct Scope		// one of the two pictures of the map
	{
		RECT area;
		View view;
		bool inset;
	};

	void MakeFonts(HDC context, const Frame& frame);
	void DrawMap(HDC context, const Frame& frame, const Scope& scope, PictureCache& cache);
	void DrawStatic(HDC context, const Frame& frame, const Scope& scope);
	void DrawRings(HDC context, const Frame& frame, const Scope& scope);
	void DrawCompass(HDC context, const Frame& frame, const Scope& scope);
	void DrawMark(HDC context, POINT at, const MapMark& mark);
	HFONT FontOf(const MapMark& mark) const;
	int SizeOf(const MapMark& mark) const;
	RECT AreaOf(HDC context, POINT at, const MapMark& mark) const;
	void DrawBearings(HDC context, const Frame& frame, const Scope& scope);
	void DrawBearingLine(HDC context, const Frame& frame, const Scope& scope, const GeoPoint& from, const GeoPoint& to);
	void DrawClutter(HDC context, const Frame& frame, const Scope& scope);
	void DrawPaint(HDC context, const Frame& frame, const View& view, const GeoPoint& place, bool current);
	void DrawTarget(HDC context, const Frame& frame, const Scope& scope, const Target& target);
	void DrawLabel(HDC context, const Frame& frame, const Scope& scope, const Target& target, POINT plot, bool full);
	void DrawPanel(HDC context, const Frame& frame);
	void DrawBox(HDC context, const Frame& frame);
	void DrawInset(HDC context, const Frame& frame);
	void DrawFilters(HDC context, const Frame& frame);
	void DrawModeS(HDC context, const Frame& frame);
	void DrawStatus(HDC context, const Frame& frame);
	void DrawShortStatus(HDC context, const Frame& frame);
	void DrawMessages(HDC context, const Frame& frame);
	void DrawFlags(HDC context, const Frame& frame);
	void DrawPrompt(HDC context, const Frame& frame);
	void DrawMenu(HDC context, const Frame& frame);
	void DrawButton(HDC context, const MapSet& maps, const RECT& area, const std::string& label, int size, bool lit, bool dim = false);
	void DrawInstrument(HDC context, const Frame& frame, Instrument instrument);
	void DrawWindow(HDC context, const Frame& frame);

	HFONT m_Fonts[FONT_COUNT] = {};
	std::vector<int> m_FontKey;		// what the fonts were made for
	int m_NameSize = 0;				// of names on the map, and with them the symbols
	int m_CompassSize = 0;
	int m_LabelSize = 0;
	int m_Stroke = 1;				// width of the lines that go with a label
	int m_ButtonSize = 0;
	PictureCache m_MainCache;
	PictureCache m_InsetCache;
	PictureCache m_InstrumentCaches[INSTRUMENT_COUNT];
	std::vector<Hit> m_Hits;
};

} // namespace ESRDS1600
