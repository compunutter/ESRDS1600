#include "Painter.hpp"

#include "Geo.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <functional>

namespace ESRDS1600
{
namespace
{

// EuroScope updates a target about this often, and keeps this much history of it.
const int SECONDS_PER_UPDATE = 5;

class Selected
{
public:
	Selected(HDC context, HGDIOBJ object) : m_Context(context), m_Previous(SelectObject(context, object)) {}
	~Selected() { SelectObject(m_Context, m_Previous); }
	Selected(const Selected&) = delete;
	Selected& operator=(const Selected&) = delete;

private:
	HDC m_Context;
	HGDIOBJ m_Previous;
};

class Pen
{
public:
	Pen(HDC context, Color color, int width = 1, LineStyle style = LineStyle::Solid)
		: m_Pen(Make(color, width, style)), m_Selected(context, m_Pen) {}

private:
	struct Handle
	{
		explicit Handle(HPEN pen) : pen(pen) {}
		~Handle() { DeleteObject(pen); }
		operator HGDIOBJ() const { return pen; }
		HPEN pen;
	};

	static HPEN Make(Color color, int width, LineStyle style)
	{
		if (style == LineStyle::Solid)
			return CreatePen(PS_SOLID, width, color);
		LOGBRUSH brush = { BS_SOLID, color, 0 };
		// In units of three pixels.
		const DWORD dashes[] = { 4, 2 };
		const DWORD dots[] = { 1, 2 };
		const DWORD shorts[] = { 2, 1 };
		return ExtCreatePen(PS_COSMETIC | PS_USERSTYLE, 1, &brush, 2, style == LineStyle::Dash ? dashes : style == LineStyle::ShortDash ? shorts : dots);
	}

	Handle m_Pen;			// outlives the selection below
	Selected m_Selected;
};

class Clip
{
public:
	Clip(HDC context, const RECT& area) : m_Context(context), m_Saved(SaveDC(context))
	{
		IntersectClipRect(context, area.left, area.top, area.right, area.bottom);
	}
	~Clip() { RestoreDC(m_Context, m_Saved); }
	Clip(const Clip&) = delete;
	Clip& operator=(const Clip&) = delete;

private:
	HDC m_Context;
	int m_Saved;
};

POINT Whole(const Point& point)
{
	// GDI misbehaves with coordinates beyond 27 bits.
	return { static_cast<LONG>(std::lround(std::clamp(point.x, -1.0e7, 1.0e7))),
		static_cast<LONG>(std::lround(std::clamp(point.y, -1.0e7, 1.0e7))) };
}

void Fill(HDC context, const RECT& area, Color color)
{
	const HBRUSH brush = CreateSolidBrush(color);
	FillRect(context, &area, brush);
	DeleteObject(brush);
}

// Rings that go the same way round are filled as one. What is under them shows through a fill of less
// than a hundred percent.
void Shade(HDC context, const RECT& area, const View& view, const std::vector<std::vector<GeoPoint>>& rings, Color color, int percent)
{
	std::vector<POINT> points;
	std::vector<INT> counts;
	for (const std::vector<GeoPoint>& ring : rings)
	{
		for (const GeoPoint& corner : ring)
			points.push_back(Whole(view.ToScreen(corner)));
		counts.push_back(static_cast<INT>(ring.size()));
	}
	const int saved = SaveDC(context);
	SetPolyFillMode(context, WINDING);
	BeginPath(context);
	PolyPolygon(context, points.data(), counts.data(), static_cast<int>(counts.size()));
	EndPath(context);
	SelectClipPath(context, RGN_AND);
	if (percent >= 100)
		Fill(context, area, color);
	else
	{
		const HDC one = CreateCompatibleDC(context);
		const HBITMAP pixel = CreateCompatibleBitmap(context, 1, 1);
		{
			const Selected bitmap(one, pixel);
			SetPixelV(one, 0, 0, color);
			const BLENDFUNCTION blend = { AC_SRC_OVER, 0, static_cast<BYTE>(percent * 255 / 100), 0 };
			GdiAlphaBlend(context, area.left, area.top, WidthOf(area), HeightOf(area), one, 0, 0, 1, 1, blend);
		}
		DeleteObject(pixel);
		DeleteDC(one);
	}
	RestoreDC(context, saved);
}

void Line(HDC context, long x1, long y1, long x2, long y2)
{
	MoveToEx(context, x1, y1, NULL);
	LineTo(context, x2, y2);
}

void Box(HDC context, const RECT& area)
{
	const POINT corners[] = { { area.left, area.top }, { area.right - 1, area.top }, { area.right - 1, area.bottom - 1 },
		{ area.left, area.bottom - 1 }, { area.left, area.top } };
	Polyline(context, corners, 5);
}

// The places of all text are worked out for Arial. Other fonts leave more or less room above the
// letters, which is taken out here.
void Write(HDC context, long x, long y, const std::string& text, Color color, UINT align = TA_LEFT | TA_TOP)
{
	TEXTMETRICA metrics;
	if (GetTextMetricsA(context, &metrics))
	{
		const long lower = metrics.tmAscent - std::lround((metrics.tmHeight - metrics.tmInternalLeading) * 0.905);
		if (std::abs(lower) > 1)
			y -= lower;
	}
	SetTextColor(context, color);
	SetTextAlign(context, align);
	TextOutA(context, x, y, text.c_str(), static_cast<int>(text.size()));
}

SIZE Measure(HDC context, const std::string& text)
{
	SIZE size = {};
	GetTextExtentPoint32A(context, text.c_str(), static_cast<int>(text.size()), &size);
	return size;
}

std::string Format(const char* format, ...)
{
	char text[200];
	va_list arguments;
	va_start(arguments, format);
	std::vsnprintf(text, sizeof text, format, arguments);
	va_end(arguments);
	return text;
}

std::string DegreesAndMinutes(double degrees, const char* format, char positive, char negative)
{
	const double minutes = std::floor(std::fabs(degrees) * 6000.0 + 0.5) / 100.0;
	const int whole = static_cast<int>(minutes / 60.0 + 1e-9);
	return Format(format, whole, minutes - whole * 60.0) + " " + (degrees < 0.0 ? negative : positive);
}

int WholeBearing(double degrees)
{
	const int whole = static_cast<int>(std::lround(WholeTurn(degrees))) % 360;
	return whole == 0 ? 360 : whole;
}

GeoPoint PlaceOf(const Anchor& anchor, const Traffic& traffic)
{
	const Target* target = FindTarget(traffic, anchor.callsign);
	return target != nullptr ? target->position : anchor.position;
}

double PixelsPerNm(const View& view, const GeoPoint& at)
{
	const Point here = view.ToScreen(at), north = view.ToScreen({ at.lat + 1.0 / 60.0, at.lon });
	return std::hypot(north.x - here.x, north.y - here.y);
}

// Text on a flag or a button that is lit.
Color OnLit(const MapSet& maps)
{
	return maps.ColorOf(maps.colors.count("flag_text") != 0 ? "flag_text" : "message_text", "background");
}

} // namespace

double MeasureRange(const View& view, const Layout& layout)
{
	const POINT centre = layout.Centre();
	const Point middle = { static_cast<double>(centre.x), static_cast<double>(centre.y) };
	return layout.Radius() / PixelsPerNm(view, view.ToPlace(middle));
}

View InsetView(const Settings& settings, const MapSet& maps, const RECT& area)
{
	GeoPoint centre = maps.airfield;
	const bool final = settings.insetPlace == InsetPlace::FirstFinal || settings.insetPlace == InsetPlace::SecondFinal;
	if (settings.insetPlace == InsetPlace::Point)
		centre = { settings.insetLat, settings.insetLon };
	else if (final && !maps.runways.empty())
	{
		// Three quarters of the range out, which leaves the airfield in view.
		const Runway& runway = maps.runways.front();
		const int end = settings.insetPlace == InsetPlace::FirstFinal ? 0 : 1;
		centre = Destination(runway.threshold[end], Bearing(runway.threshold[1 - end], runway.threshold[end]),
			settings.insetRange * 0.75);
	}
	const Point middle = { (area.left + area.right) / 2.0, (area.top + area.bottom) / 2.0 };
	return View(centre, middle, std::max(1, std::min(WidthOf(area), HeightOf(area))) / 2.0 / settings.insetRange);
}

std::string TargetAt(const Traffic& traffic, const Settings& settings, const View& view, POINT point, double reach)
{
	std::string nearest;
	double best = reach;
	for (const Target& target : traffic)
	{
		if ((!(settings.ssr && target.secondary) && !(settings.primary && target.primary)) || IsHidden(target, settings))
			continue;
		const Point plot = view.ToScreen(target.position);
		const double distance = std::hypot(plot.x - point.x, plot.y - point.y);
		if (distance <= best)
		{
			best = distance;
			nearest = target.callsign;
		}
	}
	return nearest;
}

bool PictureCache::Prepare(HDC screen, const RECT& area, const MapSet* maps, const View& view, const std::vector<double>& settings)
{
	const bool sameSize = m_Context != NULL && WidthOf(area) == WidthOf(m_Area) && HeightOf(area) == HeightOf(m_Area);
	if (m_Drawn && sameSize && EqualRect(&area, &m_Area) && maps == m_Maps && view == m_View && settings == m_Settings)
		return false;
	if (!sameSize)
	{
		Drop();
		m_Context = CreateCompatibleDC(screen);
		m_Bitmap = CreateCompatibleBitmap(screen, std::max(1, WidthOf(area)), std::max(1, HeightOf(area)));
		if (m_Context == NULL || m_Bitmap == NULL)
		{
			Drop();
			return false;
		}
		m_Previous = SelectObject(m_Context, m_Bitmap);
	}
	m_Area = area;
	m_Maps = maps;
	m_View = view;
	m_Settings = settings;
	m_Drawn = true;
	SetViewportOrgEx(m_Context, -area.left, -area.top, NULL);
	return true;
}

void PictureCache::Drop()
{
	if (m_Previous != NULL)
		SelectObject(m_Context, m_Previous);
	if (m_Bitmap != NULL)
		DeleteObject(m_Bitmap);
	if (m_Context != NULL)
		DeleteDC(m_Context);
	m_Context = NULL;
	m_Bitmap = NULL;
	m_Previous = NULL;
	m_Drawn = false;
}

Painter::~Painter()
{
	for (HFONT font : m_Fonts)
		if (font != NULL)
			DeleteObject(font);
}

// The names on the real map are about half as high as the numbers of the compass. They are not
// made quite as small here, because most screens have fewer pixels than the real one.
void Painter::MakeFonts(HDC context, const Frame& frame)
{
	const Layout& layout = frame.layout;
	const Settings& settings = frame.console->settings;
	const int height = HeightOf(layout.map), window = frame.window == nullptr ? 0 : frame.window->PlaceOn(layout.screen).text;
	const std::vector<int> key = { height, layout.text, WidthOf(layout.cells[0]), window, settings.font, settings.mapText, settings.labelText,
		settings.smooth, settings.largeLabels, WidthOf(layout.inset), HeightOf(layout.inset) };
	if (key == m_FontKey)
		return;
	for (HFONT& font : m_Fonts)
		if (font != NULL)
			DeleteObject(font);
	m_FontKey = key;
	const auto percent = [](int size, int by) { return std::max(6, (size * by + 50) / 100); };
	m_NameSize = percent(std::clamp(height / 120, 11, 18), settings.mapText);
	m_CompassSize = percent(std::clamp(height / 84, 11, 20), settings.mapText);
	m_LabelSize = percent(std::clamp(height / 85, 13, 22), settings.labelText * (settings.largeLabels ? 125 : 100) / 100);

	m_Stroke = std::max(1, (m_LabelSize + 4) / 9);		// of its bold letters

	const auto make = [&](int size, bool bold)
	{
		return CreateFontA(-size, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_TT_PRECIS,
			CLIP_DEFAULT_PRECIS, settings.smooth ? ANTIALIASED_QUALITY : NONANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, FONTS[settings.font]);
	};
	m_Fonts[NameFont] = make(m_NameSize, false);
	m_Fonts[NameBoldFont] = make(m_NameSize, true);
	m_Fonts[CompassFont] = make(m_CompassSize, false);
	m_Fonts[MapBoldFont] = make(m_CompassSize, true);
	m_Fonts[MapLargeFont] = make(m_CompassSize * 3 / 2, false);
	m_Fonts[LabelFont] = make(m_LabelSize, true);
	m_Fonts[PanelFont] = make(layout.text, false);
	m_Fonts[PanelBoldFont] = make(layout.text, true);
	m_Fonts[QnhFont] = make(layout.text * 3 / 2, true);
	m_Fonts[CursorFont] = make(layout.text * 9 / 8, false);
	m_Fonts[EntryFont] = make(layout.text * 3, false);
	m_Fonts[WindowFont] = make(std::max(12, window), false);
	m_Fonts[WindowBoldFont] = make(std::max(12, window), true);
	m_Fonts[FilterFont] = make(std::max(8, std::min(WidthOf(layout.inset), HeightOf(layout.inset)) * 17 / 400), false);
	m_Fonts[PageFont] = make(std::max(8, std::min(WidthOf(layout.inset) * 9 / 200, HeightOf(layout.inset) * 9 / 250)), false);

	// The buttons stay as they are, so what is on them can only grow until it fills them.
	m_ButtonSize = std::max(9, layout.text * 4 / 5);
	// While there is no menu there is nothing to fit them in.
	const int room = WidthOf(layout.cells[0]) == 0 ? 10000 : WidthOf(layout.cells[0]) * 19 / 20;
	m_Fonts[ButtonFont] = make(m_ButtonSize, false);
	int widest = 0;
	{
		const Selected font(context, m_Fonts[ButtonFont]);
		widest = Measure(context, "DELEGATED").cx;
	}
	if (widest > room && m_ButtonSize > 7)
	{
		DeleteObject(m_Fonts[ButtonFont]);
		m_ButtonSize = std::max(7, m_ButtonSize * room / widest);
		m_Fonts[ButtonFont] = make(m_ButtonSize, false);
	}
}

void Painter::Paint(HDC context, const Frame& frame)
{
	m_Hits.clear();
	if (frame.maps == nullptr || frame.console == nullptr || frame.traffic == nullptr || !frame.view.IsValid())
		return;
	const Settings& settings = frame.console->settings;
	MakeFonts(context, frame);

	const int saved = SaveDC(context);
	SetBkMode(context, TRANSPARENT);
	// Beside a display that is narrower than the screen.
	const RECT& screen = frame.layout.screen;
	const RECT& area = frame.layout.area;
	for (const RECT& side : { RECT{ screen.left, screen.top, area.left, screen.bottom }, RECT{ area.right, screen.top, screen.right, screen.bottom },
		RECT{ area.left, screen.top, area.right, area.top }, RECT{ area.left, area.bottom, area.right, screen.bottom } })
		if (WidthOf(side) > 0 && HeightOf(side) > 0)
			Fill(context, side, RGB(0, 0, 0));
	{
		const Clip clip(context, frame.layout.area);
		DrawMap(context, frame, { frame.layout.area, frame.view, false }, m_MainCache);
		if (frame.layout.box)
			DrawBox(context, frame);
		else
		{
			DrawPanel(context, frame);
			DrawInset(context, frame);

			const Pen line(context, frame.maps->ColorOf("panel_line"), 2);
			const RECT& inset = frame.layout.inset;
			if (frame.layout.tall)
				Line(context, inset.right, inset.top, inset.right, inset.bottom);
			else
				Line(context, inset.left, inset.bottom, inset.right, inset.bottom);
			Box(context, frame.layout.panel);
		}
	}
	for (Instrument instrument : frame.stack)
		if (settings.*INSTRUMENTS[static_cast<int>(instrument)].shown)
			DrawInstrument(context, frame, instrument);
	if (frame.window != nullptr && frame.window->open)
		DrawWindow(context, frame);
	RestoreDC(context, saved);
}

// ---- the map --------------------------------------------------------------------------------

void Painter::DrawMap(HDC context, const Frame& frame, const Scope& scope, PictureCache& cache)
{
	const Settings& settings = frame.console->settings;
	const Clip clip(context, scope.area);

	std::vector<double> key = { static_cast<double>(settings.rings), static_cast<double>(m_NameSize),
		static_cast<double>(m_CompassSize), static_cast<double>(settings.font), settings.smooth ? 1.0 : 0.0 };
	key.push_back(static_cast<double>(settings.dangerAreas));
	key.push_back(settings.compass ? 1.0 : 0.0);
	// The same layers may be on two maps that leave out different things.
	const VideoMap* const map = frame.console->MapOf(scope.inset);
	key.push_back(static_cast<double>(frame.maps->serial));
	key.push_back(map == nullptr ? 0.0 : static_cast<double>(map->number));
	for (std::size_t layer : frame.console->Layers(scope.inset))
		key.push_back(static_cast<double>(layer));
	if (cache.Prepare(context, scope.area, frame.maps, scope.view, key))
	{
		SetBkMode(cache.Context(), TRANSPARENT);
		DrawStatic(cache.Context(), frame, scope);
	}
	if (cache.Context() != NULL)
		BitBlt(context, scope.area.left, scope.area.top, WidthOf(scope.area), HeightOf(scope.area),
			cache.Context(), scope.area.left, scope.area.top, SRCCOPY);
	else
		DrawStatic(context, frame, scope);

	if (settings.primary && settings.clutter)
		DrawClutter(context, frame, scope);
	DrawBearings(context, frame, scope);

	// Oldest paints first over all aircraft, then what matters more on top.
	if (settings.primary)
	{
		const std::size_t most = settings.primaryTrail / SECONDS_PER_UPDATE;
		for (const Target& target : *frame.traffic)
		{
			if (!target.primary)
				continue;
			// The primary radar is a turn behind the secondary plot, as in the photographs. That
			// also keeps the paint from hiding the cross.
			const std::size_t newest = settings.ssr && target.secondary && !target.history.empty() ? 1 : 0;
			for (std::size_t i = std::min(most + newest, target.history.size()); i-- > newest;)
				DrawPaint(context, frame, scope.view, target.history[i], false);
			DrawPaint(context, frame, scope.view, newest == 0 ? target.position : target.history.front(), true);
		}
	}
	for (const Target& target : *frame.traffic)
		DrawTarget(context, frame, scope, target);
}

void Painter::DrawStatic(HDC context, const Frame& frame, const Scope& scope)
{
	const MapSet& maps = *frame.maps;
	Fill(context, scope.area, maps.ColorOf("background"));

	const std::vector<std::size_t> layers = frame.console->Layers(scope.inset);
	const VideoMap* const map = frame.console->MapOf(scope.inset);
	const auto isShown = [&](std::size_t item) { return map == nullptr || map->without.count(item) == 0; };
	std::vector<POINT> points;
	for (std::size_t index : layers)
		for (const MapFill& fill : maps.layers[index].fills)
			if (isShown(fill.item))
				Shade(context, scope.area, scope.view, fill.rings, fill.color, fill.percent);
	for (std::size_t index : layers)
		for (const MapArea& area : maps.layers[index].areas)
			if ((frame.console->settings.dangerAreas >> area.number & 1) != 0 && isShown(area.item))
			{
				if (area.percent < 100)
				{
					Shade(context, scope.area, scope.view, { area.corners }, area.color, area.percent);
					continue;
				}
				points.clear();
				for (const GeoPoint& corner : area.corners)
					points.push_back(Whole(scope.view.ToScreen(corner)));
				const Pen pen(context, area.color);
				const HBRUSH brush = CreateSolidBrush(area.color);
				{
					const Selected filling(context, brush);
					Polygon(context, points.data(), static_cast<int>(points.size()));
				}
				DeleteObject(brush);
			}
	DrawRings(context, frame, scope);
	for (std::size_t index : layers)
		for (const MapLine& line : maps.layers[index].lines)
		{
			const POINT low = Whole(scope.view.ToScreen(line.southWest)), high = Whole(scope.view.ToScreen(line.northEast));
			if (high.x < scope.area.left || low.x > scope.area.right || low.y < scope.area.top || high.y > scope.area.bottom || !isShown(line.item))
				continue;
			points.clear();
			for (const GeoPoint& point : line.points)
				points.push_back(Whole(scope.view.ToScreen(point)));
			const Pen pen(context, line.color, line.width, line.style);
			Polyline(context, points.data(), static_cast<int>(points.size()));
		}
	// A text without a symbol gives way to the other names, up or down.
	std::vector<RECT> taken;
	for (bool symbols : { true, false })
		for (std::size_t index : layers)
			for (const MapMark& mark : maps.layers[index].marks)
			{
				POINT at = Whole(scope.view.ToScreen(mark.position));
				if ((mark.symbol != Symbol::None) != symbols || !PtInRect(&scope.area, at) || !isShown(mark.item))
					continue;
				RECT area = AreaOf(context, at, mark);
				for (int step : { 0, 1, -1, 2, -2, 3, -3 })
				{
					RECT moved = area, common;
					OffsetRect(&moved, 0, step * m_NameSize);
					if (symbols || std::none_of(taken.begin(), taken.end(), [&](const RECT& other) { return IntersectRect(&common, &moved, &other) != 0; }))
					{
						at.y += step * m_NameSize;
						area = moved;
						break;
					}
				}
				taken.push_back(area);
				DrawMark(context, at, mark);
			}
	if (!scope.inset && frame.console->settings.compass)
		DrawCompass(context, frame, scope);
}

void Painter::DrawRings(HDC context, const Frame& frame, const Scope& scope)
{
	const int spacing = frame.console->settings.rings;
	if (spacing <= 0)
		return;
	const GeoPoint centre = frame.maps->radar;
	double furthest = 0.0;
	for (const Point& corner : { Point{ double(scope.area.left), double(scope.area.top) }, Point{ double(scope.area.right), double(scope.area.top) },
		Point{ double(scope.area.left), double(scope.area.bottom) }, Point{ double(scope.area.right), double(scope.area.bottom) } })
		furthest = std::max(furthest, DistanceNm(centre, scope.view.ToPlace(corner)));

	// Dots of two pixels, closer together than those of a dotted line on the map.
	const Color color = frame.maps->ColorOf("ring");
	const double pixels = PixelsPerNm(scope.view, centre);
	const int most = std::min(static_cast<int>(furthest / spacing), 60);
	for (int ring = 1; ring <= most; ++ring)
	{
		const double radius = ring * spacing;
		if (frame.maps->ringStyle != LineStyle::Dot || frame.maps->ringNumbers)
		{
			// The number is in a gap at the top.
			const std::string number = frame.maps->ringNumbers ? Format("%d", ring * spacing) : std::string();
			const Selected font(context, m_Fonts[CompassFont]);
			const double gap = number.empty() ? 0.0 : (Measure(context, number).cx / 2.0 + 4.0) / std::max(1.0, radius * pixels) / RADIAN;
			const int steps = 180;
			std::vector<POINT> points;
			for (int step = 0; step <= steps; ++step)
				points.push_back(Whole(scope.view.ToScreen(Destination(centre, gap + (360.0 - 2.0 * gap) * step / steps, radius))));
			{
				const Pen pen(context, color, 1, frame.maps->ringStyle);
				Polyline(context, points.data(), static_cast<int>(points.size()));
			}
			const POINT top = Whole(scope.view.ToScreen(Destination(centre, 0.0, radius)));
			if (!number.empty())
				Write(context, top.x, top.y - m_CompassSize * 9 / 16, number, color, TA_CENTER | TA_TOP);
			continue;
		}
		const int dots = std::max(24, static_cast<int>(2.0 * PI * radius * pixels / 6.0));
		// The places between two whole steps are close enough to a straight line.
		const int steps = 180;
		std::vector<Point> corners;
		for (int step = 0; step <= steps; ++step)
			corners.push_back(scope.view.ToScreen(Destination(centre, step * 360.0 / steps, radius)));
		for (int dot = 0; dot < dots; ++dot)
		{
			const double at = static_cast<double>(dot) * steps / dots;
			const int step = static_cast<int>(at);
			const double rest = at - step;
			const POINT place = Whole({ corners[step].x + (corners[step + 1].x - corners[step].x) * rest,
				corners[step].y + (corners[step + 1].y - corners[step].y) * rest });
			if (!PtInRect(&scope.area, place))
				continue;
			SetPixelV(context, place.x, place.y, color);
			SetPixelV(context, place.x + 1, place.y, color);
		}
	}
}

// Just inside the edge of the map, whatever the range. Magnetic.
void Painter::DrawCompass(HDC context, const Frame& frame, const Scope& scope)
{
	const MapSet& maps = *frame.maps;
	const double range = MeasureRange(scope.view, frame.layout);
	const double pixel = range / frame.layout.Radius();
	const double radius = range - 3.0 * pixel;
	const auto at = [&](double magnetic, double inwards)
	{
		return scope.view.ToScreen(Destination(maps.radar, magnetic - maps.variation, radius - inwards * pixel));
	};

	const int unit = m_CompassSize;
	{
		const Pen thick(context, maps.ColorOf("compass"), 2);
		std::vector<POINT> points;
		for (int bearing = 0; bearing <= 360; ++bearing)
			points.push_back(Whole(at(bearing, 0.0)));
		Polyline(context, points.data(), static_cast<int>(points.size()));
	}
	{
		const Pen thin(context, maps.ColorOf("compass"));
		for (int bearing = 0; bearing < 360; ++bearing)
		{
			const double length = bearing % 10 == 0 ? unit * 1.0 : bearing % 5 == 0 ? unit * 0.75 : unit * 0.4;
			const POINT from = Whole(at(bearing, 0.0)), to = Whole(at(bearing, length));
			Line(context, from.x, from.y, to.x, to.y);
		}
	}
	const Selected font(context, m_Fonts[CompassFont]);
	for (int bearing = 10; bearing <= 360; bearing += 10)
	{
		const POINT middle = Whole(at(bearing, unit * 2.1));
		Write(context, middle.x, middle.y - unit * 9 / 16, Format("%03d", bearing), maps.ColorOf("compass_text"), TA_CENTER | TA_TOP);
	}
}

HFONT Painter::FontOf(const MapMark& mark) const
{
	return m_Fonts[mark.style == TextStyle::Large ? MapLargeFont : mark.style == TextStyle::Bold ? NameBoldFont : NameFont];
}

int Painter::SizeOf(const MapMark& mark) const
{
	return mark.style == TextStyle::Large ? m_CompassSize * 3 / 2 : m_NameSize;
}

// Of a mark with its text.
RECT Painter::AreaOf(HDC context, POINT at, const MapMark& mark) const
{
	const long unit = std::max(3, m_NameSize * 5 / 12), height = SizeOf(mark) * 9 / 8;
	const Selected font(context, FontOf(mark));
	const long width = mark.style == TextStyle::None || mark.text.empty() ? 0 : Measure(context, mark.text).cx;
	long left = at.x - width / 2, top = at.y - height / 2;
	if (mark.symbol == Symbol::None)
		return { left, top, left + width, top + height };
	switch (mark.side)
	{
	case TextSide::Right: left = at.x + unit + 3; break;
	case TextSide::Above: top = at.y - unit - height; break;
	case TextSide::Below: top = at.y + unit; break;
	case TextSide::BelowLeft: left = at.x + unit - width; top = at.y + unit; break;
	}
	const RECT symbol = { at.x - unit, at.y - unit, at.x + unit + 1, at.y + unit + 1 }, text = { left, top, left + width, top + height };
	RECT all;
	UnionRect(&all, &symbol, &text);
	return all;
}

void Painter::DrawMark(HDC context, POINT at, const MapMark& mark)
{
	const long unit = std::max(3, m_NameSize * 5 / 12);		// half the size of a symbol
	const Pen pen(context, mark.color);
	const Selected hollow(context, GetStockObject(NULL_BRUSH));
	long clear = unit + 3;

	switch (mark.symbol)
	{
	case Symbol::None: break;
	case Symbol::Fix:
	case Symbol::FilledFix:
	{
		const POINT corners[] = { { at.x, at.y - unit }, { at.x + unit, at.y + unit * 2 / 3 }, { at.x - unit, at.y + unit * 2 / 3 } };
		const HBRUSH brush = CreateSolidBrush(mark.color);
		{
			const Selected fill(context, mark.symbol == Symbol::FilledFix ? static_cast<HGDIOBJ>(brush) : GetStockObject(NULL_BRUSH));
			Polygon(context, corners, 3);
		}
		DeleteObject(brush);
		break;
	}
	case Symbol::Ndb:
		// Two rings of dots around a filled middle.
		for (int ring = 1; ring <= 2; ++ring)
			for (int dot = 0; dot < ring * 8; ++dot)
			{
				const double angle = dot * 2.0 * PI / (ring * 8), radius = unit * (ring == 1 ? 0.95 : 1.6);
				SetPixelV(context, at.x + std::lround(std::sin(angle) * radius), at.y + std::lround(std::cos(angle) * radius), mark.color);
			}
		Fill(context, { at.x - 1, at.y - 1, at.x + 2, at.y + 2 }, mark.color);
		break;
	case Symbol::Field:
	{
		const POINT corners[] = { { at.x, at.y - unit }, { at.x + unit, at.y }, { at.x, at.y + unit }, { at.x - unit, at.y } };
		Polygon(context, corners, 4);
		break;
	}
	case Symbol::Town:
	{
		const long arm = std::max(2L, unit * 3 / 4);
		Line(context, at.x - arm, at.y, at.x + arm + 1, at.y);
		Line(context, at.x, at.y - arm, at.x, at.y + arm + 1);
		clear = arm + 4;
		break;
	}
	case Symbol::Strip:
		Ellipse(context, at.x - unit + 1, at.y - unit + 1, at.x + unit, at.y + unit);
		break;
	case Symbol::Vrp:
	{
		Ellipse(context, at.x - unit, at.y - unit, at.x + unit + 1, at.y + unit + 1);
		const long arm = std::max(1L, unit / 2);
		Line(context, at.x - arm, at.y, at.x + arm + 1, at.y);
		Line(context, at.x, at.y - arm, at.x, at.y + arm + 1);
		Line(context, at.x - arm, at.y - arm, at.x + arm + 1, at.y + arm + 1);
		Line(context, at.x - arm, at.y + arm, at.x + arm + 1, at.y - arm - 1);
		break;
	}
	case Symbol::Mast:
		// A lattice mast with its aerials.
		Line(context, at.x, at.y - unit, at.x - unit * 2 / 3, at.y + unit);
		Line(context, at.x, at.y - unit, at.x + unit * 2 / 3, at.y + unit);
		Line(context, at.x - unit, at.y - unit, at.x + unit + 1, at.y - unit);
		Line(context, at.x - unit / 2, at.y, at.x + unit / 2 + 1, at.y);
		break;
	}
	if (mark.style == TextStyle::None || mark.text.empty())
		return;
	const Selected font(context, FontOf(mark));
	if (mark.symbol == Symbol::None)
		return Write(context, at.x, at.y - SizeOf(mark) * 9 / 16, mark.text, mark.color, TA_CENTER | TA_TOP);
	switch (mark.side)
	{
	case TextSide::Right: Write(context, at.x + clear, at.y - m_NameSize * 9 / 16, mark.text, mark.color); break;
	case TextSide::Above: Write(context, at.x, at.y - unit - m_NameSize * 5 / 4, mark.text, mark.color, TA_CENTER | TA_TOP); break;
	case TextSide::Below: Write(context, at.x, at.y + unit, mark.text, mark.color, TA_CENTER | TA_TOP); break;
	case TextSide::BelowLeft: Write(context, at.x + unit, at.y + unit, mark.text, mark.color, TA_RIGHT | TA_TOP); break;
	}
}

void Painter::DrawBearingLine(HDC context, const Frame& frame, const Scope& scope, const GeoPoint& from, const GeoPoint& to)
{
	const Color color = frame.maps->ColorOf("bearing");
	const POINT start = Whole(scope.view.ToScreen(from)), end = Whole(scope.view.ToScreen(to));
	{
		const Pen pen(context, color);
		Line(context, start.x, start.y, end.x, end.y);
	}
	const Selected font(context, m_Fonts[MapBoldFont]);
	const double variation = frame.maps->variation;
	Write(context, end.x + m_CompassSize, end.y - m_CompassSize * 5 / 3, Format("%.1fnm  %03d/%03d", DistanceNm(from, to),
		WholeBearing(Bearing(from, to) + variation), WholeBearing(Bearing(to, from) + variation)), color);
}

void Painter::DrawBearings(HDC context, const Frame& frame, const Scope& scope)
{
	const Traffic& traffic = *frame.traffic;
	const GeoPoint airfield = frame.maps->airfield;
	if (frame.console->settings.df)
	{
		const Pen pen(context, frame.maps->ColorOf("df"));
		const Selected font(context, m_Fonts[MapBoldFont]);
		const double length = MeasureRange(frame.view, frame.layout);
		for (const std::string& callsign : frame.transmitting)
		{
			const Target* target = FindTarget(traffic, callsign);
			if (target == nullptr)
				continue;
			const double bearing = Bearing(airfield, target->position);
			const POINT from = Whole(scope.view.ToScreen(airfield)), to = Whole(scope.view.ToScreen(Destination(airfield, bearing, length)));
			Line(context, from.x, from.y, to.x, to.y);
			if (scope.inset)
				continue;
			const POINT text = Whole(scope.view.ToScreen(Destination(airfield, bearing, length * 0.88)));
			Write(context, text.x + 6, text.y, Format("%03d", WholeBearing(bearing + frame.maps->variation)), frame.maps->ColorOf("df"));
		}
	}

	for (const BearingLine& line : frame.console->Lines())
		DrawBearingLine(context, frame, scope, PlaceOf(line.from, traffic), PlaceOf(line.to, traffic));
	const Anchor* pending = frame.console->Pending();
	if (pending != nullptr && frame.hasPointer && !scope.inset)
	{
		const Target* target = FindTarget(traffic, frame.under);
		const Point pointer = { static_cast<double>(frame.pointer.x), static_cast<double>(frame.pointer.y) };
		DrawBearingLine(context, frame, scope, PlaceOf(*pending, traffic),
			target != nullptr ? target->position : scope.view.ToPlace(pointer));
	}
}

// ---- aircraft -------------------------------------------------------------------------------

// Returns of the primary radar from nothing that flies: weather, waves and birds. Each stays for
// a few turns of the radar, in the same place on the map and the inset.
void Painter::DrawClutter(HDC context, const Frame& frame, const Scope& scope)
{
	const MapSet& maps = *frame.maps;
	const Color colors[] = { maps.ColorOf("paint"), maps.ColorOf("paint"), maps.ColorOf("paint_edge"), maps.ColorOf("trail") };
	const unsigned turn = (frame.time.wDay * 86400u + frame.time.wHour * 3600u + frame.time.wMinute * 60u + frame.time.wSecond) / SECONDS_PER_UPDATE;
	for (unsigned echo = 0; echo < 26; ++echo)
	{
		unsigned seed = (turn + echo * 5) / (3 + echo % 7) * 2654435761u ^ echo * 40503u;
		const auto next = [&](unsigned below)
		{
			seed = seed * 1103515245u + 12345u;
			return (seed >> 16) % below;
		};
		next(1);
		const double bearing = next(3600) / 10.0, distance = maps.radarRange * std::sqrt((next(1000) + 20) / 1020.0) * 0.95;
		const POINT at = Whole(scope.view.ToScreen(Destination(maps.radar, bearing, distance)));
		const long wide = 1 + next(7), high = 1 + next(2);
		if (PtInRect(&scope.area, at))
			Fill(context, { at.x, at.y, at.x + wide, at.y + high }, colors[next(4)]);
	}
}

// A paint of the primary radar is as wide as the beam is there, so it lies across the line
// from the radar head and grows with the distance from it.
void Painter::DrawPaint(HDC context, const Frame& frame, const View& view, const GeoPoint& place, bool current)
{
	const MapSet& maps = *frame.maps;
	const double distance = DistanceNm(maps.radar, place);
	if (distance > maps.radarRange || distance < 0.3)
		return;
	const double bearing = Bearing(maps.radar, place);
	const double half = (0.45 + 0.032 * distance) / 2.0;
	const Point left = view.ToScreen(Destination(place, bearing - 90.0, half));
	const Point right = view.ToScreen(Destination(place, bearing + 90.0, half));
	const Point middle = { (left.x + right.x) / 2.0, (left.y + right.y) / 2.0 };

	double alongX = right.x - left.x, alongY = right.y - left.y;
	const double length = std::max(1e-6, std::hypot(alongX, alongY));
	alongX /= length;
	alongY /= length;
	const double reach = std::max(length, 6.0) / 2.0;
	const double thick = std::max(2.6, 0.11 * PixelsPerNm(view, place));

	// Slightly ragged, always in the same way for the same paint.
	unsigned seed = static_cast<unsigned>(std::llround(place.lat * 1e5)) * 2654435761u ^ static_cast<unsigned>(std::llround(place.lon * 1e5));
	const int PIECES = 5;
	double shift[PIECES];
	for (double& value : shift)
	{
		seed = seed * 1103515245u + 12345u;
		value = (static_cast<int>(seed >> 16 & 3) - 1.5) * 0.18 * thick;
	}

	const auto streak = [&](Color color, double offsetX)
	{
		const HBRUSH brush = CreateSolidBrush(color);
		{
			const Selected fill(context, brush);
			const Selected none(context, GetStockObject(NULL_PEN));
			for (int i = 0; i < PIECES; ++i)
			{
				const double from = reach * (2.0 * i / PIECES - 1.0), to = reach * (2.0 * (i + 1) / PIECES - 1.0) + 0.7;
				POINT corners[4];
				int corner = 0;
				for (const auto& at : { std::pair<double, double>(from, -0.5), { to, -0.5 }, { to, 0.5 }, { from, 0.5 } })
				{
					const double across = at.second * thick + shift[i];
					corners[corner++] = Whole({ middle.x + offsetX + alongX * at.first - alongY * across,
						middle.y + alongY * at.first + alongX * across });
				}
				Polygon(context, corners, 4);
			}
		}
		DeleteObject(brush);
	};
	if (current)
	{
		streak(maps.ColorOf("paint_edge"), -std::max(1.0, thick * 0.4));
		streak(maps.ColorOf("paint"), std::max(0.0, thick * 0.15));
	}
	else
		streak(maps.ColorOf("trail"), 0.0);
}

void Painter::DrawTarget(HDC context, const Frame& frame, const Scope& scope, const Target& target)
{
	const Settings& settings = frame.console->settings;
	if (!settings.ssr || !target.secondary)
		return;
	const Color white = frame.maps->ColorOf("ssr");
	const POINT plot = Whole(scope.view.ToScreen(target.position));
	const bool selected = target.callsign == frame.console->Selected();
	const bool full = selected || target.callsign == frame.under;
	if (IsHidden(target, settings) && !selected)
		return;
	const bool filtered = IsFiltered(target, settings) && !full;

	const std::size_t trail = std::min<std::size_t>(settings.ssrTrail / SECONDS_PER_UPDATE, target.history.size());
	for (std::size_t i = 0; i < trail; ++i)
	{
		const POINT dot = Whole(scope.view.ToScreen(target.history[i]));
		Fill(context, { dot.x - 1, dot.y - 1, dot.x + 1, dot.y + 1 }, white);
	}

	if (settings.vector > 0 && target.groundSpeed > 0 && !filtered)
	{
		const POINT ahead = Whole(scope.view.ToScreen(Destination(target.position, target.track, target.groundSpeed * settings.vector / 60.0)));
		const Pen pen(context, frame.maps->ColorOf("vector"), m_Stroke);
		Line(context, plot.x, plot.y, ahead.x, ahead.y);
	}

	// A cross, with its middle filled when the primary radar sees the aircraft as well.
	const int arm = std::max(3, m_LabelSize * 5 / 16);
	{
		const Pen pen(context, white, m_Stroke);
		Line(context, plot.x - arm, plot.y - arm, plot.x + arm + 1, plot.y + arm + 1);
		Line(context, plot.x - arm, plot.y + arm, plot.x + arm + 1, plot.y - arm - 1);
	}
	if (settings.primary && target.primary && DistanceNm(frame.maps->radar, target.position) <= frame.maps->radarRange)
	{
		const long middle = arm / 2, bump = std::max(2, arm * 3 / 4);
		Fill(context, { plot.x - middle, plot.y - middle, plot.x + middle + 1, plot.y + middle + 1 }, white);
		Fill(context, { plot.x - bump, plot.y, plot.x + bump + 1, plot.y + 1 }, white);
		Fill(context, { plot.x, plot.y - bump, plot.x + 1, plot.y + bump + 1 }, white);
	}
	if (target.ident && frame.blink)
	{
		const Pen pen(context, white);
		const int box = arm + 4;
		Box(context, { plot.x - box, plot.y - box, plot.x + box + 1, plot.y + box + 1 });
	}

	const int reach = arm + 4;
	const RECT area = { plot.x - reach, plot.y - reach, plot.x + reach, plot.y + reach };
	if (PtInRect(&scope.area, plot) && (scope.inset || !frame.layout.IsOnPanel(plot)))
		m_Hits.push_back({ Hit::Part::Plot, target.callsign, area, scope.inset });
	DrawLabel(context, frame, scope, target, plot, full);
}

void Painter::DrawLabel(HDC context, const Frame& frame, const Scope& scope, const Target& target, POINT plot, bool full)
{
	const Settings& settings = frame.console->settings;
	const Label label = MakeLabel(target, settings, QnhInUse(settings, frame.status), full, frame.maps->transitionAltitude);
	const Selected font(context, m_Fonts[LabelFont]);
	const double cap = m_LabelSize * 0.716;			// height of a capital, which the photographs are measured in
	const int pitch = std::max(1, static_cast<int>(std::lround(m_LabelSize * 1.22)));
	const bool right = settings.side == LabelSide::NorthEast || settings.side == LabelSide::SouthEast;
	const bool below = settings.side == LabelSide::SouthEast || settings.side == LabelSide::SouthWest;

	const Color color = frame.maps->ColorOf(IsEmergency(target) ? "warning" : full ? "bearing" : "ssr");

	int width = 0;
	std::vector<int> widths;
	for (const LabelLine& line : label.lines)
	{
		widths.push_back(Measure(context, line.text).cx);
		width = std::max(width, widths.back() + (line.trend == Trend::None ? 0 : m_LabelSize * 3 / 4));
	}
	const int height = pitch * static_cast<int>(label.lines.size());
	const double away = label.reduced ? 1.0 : 2.7;
	long left = right ? plot.x + std::lround(cap * away) : plot.x - std::lround(cap * away) - width;
	long top = below ? plot.y + std::lround(cap * (label.reduced ? 0.6 : 1.1)) : plot.y - std::lround(cap * (label.reduced ? 0.6 : 1.1)) - height;
	const auto offset = frame.console->offsets.find(target.callsign);
	if (offset != frame.console->offsets.end() && !scope.inset && !label.reduced)
	{
		left = plot.x + offset->second.x;
		top = plot.y + offset->second.y;
	}

	if (!label.reduced)
	{
		// From just off the plot to just short of the label.
		const POINT nearest = { std::clamp<long>(plot.x, left - 3, left + width + 3), std::clamp<long>(plot.y, top + pitch / 2, top + height) };
		const double x = nearest.x - plot.x, y = nearest.y - plot.y, distance = std::hypot(x, y);
		if (distance > cap * 1.9)
		{
			const Pen pen(context, color, m_Stroke);
			const double from = cap * 1.25 / distance, to = 1.0 - cap * 0.45 / distance;
			Line(context, plot.x + std::lround(x * from), plot.y + std::lround(y * from), plot.x + std::lround(x * to), plot.y + std::lround(y * to));
		}
	}

	const RECT whole = { left - LABEL_MARGIN, top, left + width + LABEL_MARGIN, top + height };
	RECT overlap;
	const bool reachable = scope.inset ? IntersectRect(&overlap, &whole, &scope.area) != 0 : !frame.layout.TouchesPanel(whole);
	if (reachable)
		m_Hits.push_back({ Hit::Part::Label, target.callsign, whole, scope.inset });

	const bool offered = target.offered && frame.blink;
	for (std::size_t i = 0; i < label.lines.size(); ++i)
	{
		const LabelLine& line = label.lines[i];
		const long y = top + static_cast<long>(i) * pitch;
		if (!(offered && line.kind == LabelLine::Kind::Name))
			Write(context, left, y, line.text, color);
		if (line.kind == LabelLine::Kind::Name && target.mine)
		{
			const Pen pen(context, color);
			Line(context, left, y + m_LabelSize, left + widths[i], y + m_LabelSize);
		}
		if (line.kind == LabelLine::Kind::Level)
		{
			const long x = left + widths[i] + std::max(4, m_LabelSize * 3 / 8);
			const Pen pen(context, color, m_Stroke);
			const long high = y, low = y + pitch - 2, head = std::max(2, m_LabelSize / 4), middle = y + m_LabelSize * 5 / 8;
			if (line.trend == Trend::Level)
				Line(context, x - head, middle, x + head + 1, middle);
			else if (line.trend != Trend::None)
			{
				const bool up = line.trend == Trend::Up;
				const long tip = up ? high : low, back = up ? high + head : low - head;
				Line(context, x, high, x, low);
				Line(context, x, tip, x - head, back);
				Line(context, x, tip, x + head, back);
			}
		}
		if (reachable && full && (line.kind == LabelLine::Kind::Level || line.kind == LabelLine::Kind::Speed))
			m_Hits.push_back({ line.kind == LabelLine::Kind::Level ? Hit::Part::Level : Hit::Part::Speed, target.callsign,
				{ whole.left, y, whole.right, y + pitch }, scope.inset });
	}
}

// ---- the panel ------------------------------------------------------------------------------

void Painter::DrawPanel(HDC context, const Frame& frame)
{
	const Layout& layout = frame.layout;
	Fill(context, layout.panel, frame.maps->ColorOf("panel", "background"));
	{
		const Pen pen(context, frame.maps->ColorOf("panel_line"), 2);
		const RECT& menu = layout.menu;
		if (layout.tall)
			Line(context, menu.left, menu.top, menu.left, menu.bottom);
		else
			Line(context, menu.left, menu.top, menu.right, menu.top);
		if (!frame.console->Alerts().empty())
			Box(context, layout.message);
	}
	DrawStatus(context, frame);
	DrawFlags(context, frame);
	DrawMessages(context, frame);
	DrawPrompt(context, frame);
	DrawMenu(context, frame);
}

// The status alone, and what is open besides it.
void Painter::DrawBox(HDC context, const Frame& frame)
{
	const Layout& layout = frame.layout;
	const MapSet& maps = *frame.maps;
	const auto isThere = [](const RECT& area) { return WidthOf(area) > 0 && HeightOf(area) > 0; };
	const auto outline = [&](const RECT& area)
	{
		const Pen pen(context, maps.ColorOf("panel_line"), 2);
		Box(context, { area.left + 1, area.top + 1, area.right, area.bottom });
	};
	if (isThere(layout.inset))
	{
		DrawInset(context, frame);
		outline(layout.inset);
	}
	Fill(context, layout.panel, maps.ColorOf("panel", "background"));
	DrawShortStatus(context, frame);
	DrawFlags(context, frame);
	if (!frame.console->Alerts().empty())
	{
		// The first is the worst. How many more there are is behind it.
		const std::vector<Alert>& alerts = frame.console->Alerts();
		Fill(context, layout.message, maps.ColorOf(alerts.front().warning ? "warning" : "caution"));
		const Clip clip(context, layout.message);
		const Selected font(context, m_Fonts[PanelFont]);
		Write(context, layout.message.left + layout.text / 2, (layout.message.top + layout.message.bottom - layout.text * 9 / 8) / 2,
			alerts.front().text + (alerts.size() > 1 ? Format("  +%d", static_cast<int>(alerts.size()) - 1) : std::string()), maps.ColorOf("message_text", "background"));
	}
	outline(layout.panel);
	if (!isThere(layout.menu))
		return;
	const RECT open = { layout.menu.left, layout.prompt.top, layout.menu.right, layout.menu.bottom };
	Fill(context, open, maps.ColorOf("panel", "background"));
	DrawPrompt(context, frame);
	DrawMenu(context, frame);
	outline(open);
}

// A map, or a page in its place.
void Painter::DrawInset(HDC context, const Frame& frame)
{
	const Settings& settings = frame.console->settings;
	const RECT& area = frame.layout.inset;
	if (settings.insetPlace == InsetPlace::Nothing)
		return;
	if (!IsPage(settings.insetPlace))
		return DrawMap(context, frame, { area, InsetView(settings, *frame.maps, area), true }, m_InsetCache);
	if (frame.layout.box)
		Fill(context, area, frame.maps->ColorOf("page", "background"));
	if (settings.insetPlace == InsetPlace::Filters)
		DrawFilters(context, frame);
	else
		DrawModeS(context, frame);
}

// What an aircraft sends of itself, after the photograph of Yeovilton. What EuroScope does not know
// stays empty.
void Painter::DrawModeS(HDC context, const Frame& frame)
{
	const RECT& area = frame.layout.inset;
	const MapSet& maps = *frame.maps;
	const Clip clip(context, area);
	const int width = WidthOf(area), height = HeightOf(area);
	const auto down = [&](double share) { return area.top + std::lround(height * share); };
	const long left = area.left + width / 24, right = area.right - width / 24, value = area.left + width * 3 / 5;
	Fill(context, { area.left, area.top, area.right, down(0.072) }, maps.ColorOf("page_title", "panel_dim"));
	{
		const Pen pen(context, maps.ColorOf("page_line", "panel_line"));
		Box(context, { left, down(0.105), right, down(0.94) });
		Line(context, left, down(0.165), right, down(0.165));
	}

	const std::string& selected = frame.console->Selected();
	const Target* const target = FindTarget(*frame.traffic, selected.empty() ? frame.under : selected);
	const bool known = target != nullptr && target->secondary;
	std::string ident, latitude, longitude, level, speed, track, time;
	if (known)
	{
		ident = target->callsign;
		latitude = DegreesAndMinutes(target->position.lat, "%02d %05.2f", 'N', 'S');
		longitude = DegreesAndMinutes(target->position.lon, "%03d %05.2f", 'E', 'W');
		level = target->modeC ? LevelText(target->flightLevel, 0) : std::string();
		speed = Format("%d", target->groundSpeed);
		track = Format("%03d", WholeBearing(target->track));
		time = Format("%02d:%02d:%02d", frame.time.wHour, frame.time.wMinute, frame.time.wSecond);
	}
	const std::pair<const char*, std::string> rows[] = { { "RECEIVER IDENT", "" }, { "Data Source SAC/SIC", "" }, { "", "" },
		{ "AIRCRAFT IDENT", "" }, { "Mode S Ident", ident }, { "Mode S Address", "" }, { "", "" },
		{ "AIRCRAFT POSITION", "" }, { "Latitude", latitude }, { "Longitude", longitude }, { "Flight Level", level }, { "Ground speed", speed },
		{ "True track angle", track }, { "", "" }, { "TIME OF REPORT", "" }, { "Time of validity", time }, { "Time accuracy", "" } };
	const Color text = maps.ColorOf("page_text", "panel_text"), data = maps.ColorOf("page_value", "panel_value");
	const Selected font(context, m_Fonts[PageFont]);
	Write(context, left + 3, down(0.115), "Description", text);
	Write(context, value, down(0.115), "Parameter", text);
	double at = 0.175;
	for (const auto& row : rows)
	{
		Write(context, left + 5, down(at), row.first, text);
		Write(context, value, down(at), row.second, data);
		at += 0.0445;
	}
}

void Painter::DrawFilters(HDC context, const Frame& frame)
{
	const Clip clip(context, frame.layout.inset);
	const Selected font(context, m_Fonts[FilterFont]);
	const std::vector<FilterRow> rows = frame.console->FilterPage();
	for (int row = 0; row < FILTER_ROWS; ++row)
		for (int column = 0; column < FILTER_COLUMNS; ++column)
		{
			const RECT cell = frame.layout.FilterCell(row, column);
			Write(context, cell.left, cell.top, rows[row].cells[column], frame.maps->ColorOf(rows[row].level ? "panel_data" : "panel_text"));
		}
}

void Painter::DrawStatus(HDC context, const Frame& frame)
{
	const Layout& layout = frame.layout;
	const MapSet& maps = *frame.maps;
	const Settings& settings = frame.console->settings;
	const Clip clip(context, layout.status);
	const Color data = maps.ColorOf("panel_data"), text = maps.ColorOf("panel_text"), value = maps.ColorOf("panel_value");
	const long left = layout.status.left + layout.text * 2 / 3;
	const long column = layout.status.left + WidthOf(layout.status) * 11 / 20;
	const double pitch = HeightOf(layout.status) / 10.0;
	const auto row = [&](double number) { return layout.status.top + std::lround(pitch * (number + 0.12)); };
	const auto seconds = [](int trail) { return trail > 0 ? Format("%ds", trail) : std::string("OFF"); };

	const char* const months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
	const SYSTEMTIME& time = frame.time;
	const VideoMap* map = maps.Find(settings.map);
	{
		const Selected font(context, m_Fonts[PanelFont]);
		Write(context, left, row(0), Format("%02d:%02d.%02d %02d %s %d (ID:%s)", time.wHour, time.wMinute, time.wSecond, time.wDay,
			months[std::clamp<int>(time.wMonth, 1, 12) - 1], time.wYear,
			frame.status.position.empty() ? "--" : frame.status.position.c_str()), data);
		Write(context, left, row(1), Format("Map %2d: %s", settings.map, map != nullptr ? map->name.c_str() : "NONE"), text);
		Write(context, left, row(2), "Trails: " + seconds(settings.ssrTrail) + "/" + seconds(settings.primaryTrail), text);
		Write(context, column, row(2), "Vectors: " + seconds(settings.vector * 60), text);
		Write(context, left, row(3), Format("Range:  %.1fnm", MeasureRange(frame.view, layout)), data);
		Write(context, column, row(3), "Rings: " + (settings.rings > 0 ? Format("%dnm", settings.rings) : std::string("OFF")), text);
		Write(context, left, row(4), settings.primary ? "Primary Ch:1 " + maps.primaryChannel : "Primary OFF", data);
		Write(context, left, row(5), "SSR Ch:1 " + maps.ssrChannel, data);
	}

	const int qnh = QnhInUse(settings, frame.status);
	long end = left;
	{
		const Selected font(context, m_Fonts[QnhFont]);
		const std::string shown = "QNH:  " + (qnh > 0 ? Format("%04d", qnh) : std::string("----"));
		Write(context, left, row(6), shown, data);
		end = left + Measure(context, shown).cx;
	}
	if (qnh > 0)
	{
		const Selected font(context, m_Fonts[PanelFont]);
		Write(context, std::max<long>(end + layout.text / 2, layout.status.left + WidthOf(layout.status) * 53 / 100), row(6.35),
			Format("TL%03d ", TransitionLevel(qnh, maps.transitionAltitude, maps.transitionLayer)) + QnhTime(settings, frame.status), data);
	}

	if (!frame.hasPointer)
		return;
	const GeoPoint place = frame.view.ToPlace({ static_cast<double>(frame.pointer.x), static_cast<double>(frame.pointer.y) });
	const long centre = (layout.status.left + layout.status.right) / 2;
	{
		const Selected font(context, m_Fonts[CursorFont]);
		Write(context, centre, row(7.65), Format("%.1fnm  %03d/%03d", DistanceNm(maps.radar, place),
			WholeBearing(Bearing(maps.radar, place) + maps.variation), WholeBearing(Bearing(place, maps.radar) + maps.variation)),
			value, TA_CENTER | TA_TOP);
	}
	const Selected font(context, m_Fonts[PanelFont]);
	Write(context, centre, row(8.65), DegreesAndMinutes(place.lat, "%02d %05.2f", 'N', 'S') + "  "
		+ DegreesAndMinutes(place.lon, "%03d %05.2f", 'E', 'W'), text, TA_CENTER | TA_TOP);
}

// Of the box: less of it, as in the photographs of Yeovilton and Southend.
void Painter::DrawShortStatus(HDC context, const Frame& frame)
{
	const Layout& layout = frame.layout;
	const MapSet& maps = *frame.maps;
	const Settings& settings = frame.console->settings;
	const Clip clip(context, layout.status);
	const Color data = maps.ColorOf("panel_data"), text = maps.ColorOf("panel_text"), value = maps.ColorOf("panel_value");
	const long left = layout.status.left + layout.text * 2 / 3, right = layout.status.right - layout.text * 2 / 3;
	const double pitch = HeightOf(layout.status) / 7.5;
	const auto row = [&](double number) { return layout.status.top + std::lround(pitch * (number + 0.18)); };

	const char* const months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
	const SYSTEMTIME& time = frame.time;
	const Selected font(context, m_Fonts[PanelFont]);
	Write(context, left, row(0), Format("%02d:%02d.%02d %02d %s %d (ID:%s)", time.wHour, time.wMinute, time.wSecond, time.wDay,
		months[std::clamp<int>(time.wMonth, 1, 12) - 1], time.wYear, frame.status.position.empty() ? "--" : frame.status.position.c_str()), data);
	Write(context, left, row(1), Format("Range:  %.1fnm", MeasureRange(frame.view, layout)), data);
	Write(context, left, row(2), settings.primary ? "Primary Ch:1 " + maps.primaryChannel : "Primary Ch: STANDBY", data);
	Write(context, left, row(3), settings.ssr ? "SSR Ch:1 " + maps.ssrChannel : "SSR Ch: STANDBY", data);

	const int qnh = QnhInUse(settings, frame.status);
	Write(context, left, row(4.4), "QNH:  " + (qnh > 0 ? Format("%04d  TL%03d  ", qnh, TransitionLevel(qnh, maps.transitionAltitude, maps.transitionLayer))
		+ QnhTime(settings, frame.status) : std::string("----")), data);
	if (!frame.hasPointer)
		return;
	const GeoPoint place = frame.view.ToPlace({ static_cast<double>(frame.pointer.x), static_cast<double>(frame.pointer.y) });
	Write(context, right, row(5.4), Format("%.1fnm  %03d/%03d", DistanceNm(maps.radar, place),
		WholeBearing(Bearing(maps.radar, place) + maps.variation), WholeBearing(Bearing(place, maps.radar) + maps.variation)), value, TA_RIGHT | TA_TOP);
	Write(context, right, row(6.4), DegreesAndMinutes(place.lat, "%02d %05.2f", 'N', 'S') + "  "
		+ DegreesAndMinutes(place.lon, "%03d %05.2f", 'E', 'W'), text, TA_RIGHT | TA_TOP);
}

void Painter::DrawFlags(HDC context, const Frame& frame)
{
	const Layout& layout = frame.layout;
	const MapSet& maps = *frame.maps;
	const Color text = maps.ColorOf("panel_text"), dark = OnLit(maps);

	const char* const names[FLAG_COUNT] = { "DF", "SSR", "CCS", "U/C", "O'RIDE" };
	const Selected font(context, m_Fonts[PanelFont]);
	for (int i = 0; i < FLAG_COUNT; ++i)
	{
		const RECT& flag = layout.flags[i];
		const bool lit = frame.console->FlagLit(i);
		if (lit)
			Fill(context, flag, maps.ColorOf("flag_on"));
		Write(context, (flag.left + flag.right) / 2, (flag.top + flag.bottom - layout.text) / 2 - layout.text / 10, names[i],
			lit ? dark : text, TA_CENTER | TA_TOP);
	}
}

void Painter::DrawMessages(HDC context, const Frame& frame)
{
	const Layout& layout = frame.layout;
	const Clip clip(context, layout.message);
	const Selected font(context, m_Fonts[PanelBoldFont]);
	long y = layout.message.top + layout.text / 4;
	for (const Alert& alert : frame.console->Alerts())
	{
		Write(context, layout.message.left + layout.text / 2, y, Format("%02d  %s", alert.number, alert.text.c_str()),
			frame.maps->ColorOf(alert.warning ? "warning" : "caution"));
		y += layout.text * 6 / 5;
	}
}

// What the mouse is for now.
void Painter::DrawPrompt(HDC context, const Frame& frame)
{
	const Layout& layout = frame.layout;
	const Color text = frame.maps->ColorOf("panel_text");
	const Prompt prompt = frame.console->CurrentPrompt(frame.under, frame.onMenu);
	const Clip clip(context, layout.prompt);
	const Selected font(context, m_Fonts[PanelFont]);
	const long y = layout.prompt.top + layout.text / 4, width = WidthOf(layout.prompt);
	Write(context, layout.prompt.left + layout.text, y, prompt.text, text);
	for (int button = 0; button < 3; ++button)
		Write(context, layout.prompt.left + width * (17 + button * 33) / 100, y + layout.text * 6 / 5, prompt.buttons[button], text,
			TA_CENTER | TA_TOP);
}

// Lit from the top left, as the real buttons are.
void Painter::DrawButton(HDC context, const MapSet& maps, const RECT& area, const std::string& label, int size, bool lit, bool dim)
{
	if (lit)
		Fill(context, area, maps.ColorOf("flag_on"));
	{
		const Pen dark(context, maps.ColorOf("panel_dim"));
		Line(context, area.right - 1, area.top, area.right - 1, area.bottom);
		Line(context, area.left, area.bottom - 1, area.right, area.bottom - 1);
	}
	{
		const Pen bright(context, maps.ColorOf("panel_line"), 2);
		Line(context, area.left, area.top, area.right - 1, area.top);
		Line(context, area.left, area.top, area.left, area.bottom - 1);
	}
	const std::size_t split = label.find('\n');
	const std::string first = label.substr(0, split);
	const std::string second = split == std::string::npos ? std::string() : label.substr(split + 1);
	const long centre = (area.left + area.right) / 2, middle = (area.top + area.bottom) / 2;
	const Color color = lit ? OnLit(maps) : maps.ColorOf(dim ? "panel_dim" : "panel_text");
	Write(context, centre, second.empty() ? middle - size * 9 / 16 : middle - size * 9 / 8, first, color, TA_CENTER | TA_TOP);
	if (!second.empty())
		Write(context, centre, middle, second, color, TA_CENTER | TA_TOP);
}

void Painter::DrawMenu(HDC context, const Frame& frame)
{
	const Layout& layout = frame.layout;
	const MapSet& maps = *frame.maps;
	const Color text = maps.ColorOf("panel_text");
	const auto button = [&](const RECT& area, const std::string& label, bool lit)
	{
		DrawButton(context, maps, area, label, m_ButtonSize, lit);
	};

	if (!frame.console->HasKeypad())
	{
		const Selected font(context, m_Fonts[ButtonFont]);
		const std::vector<Cell> cells = frame.console->Cells();
		for (int i = 0; i < CELL_COUNT; ++i)
			button(layout.cells[i], cells[i].text, cells[i].lit);
		return;
	}

	{
		const Selected font(context, m_Fonts[EntryFont]);
		Write(context, layout.entry.right, layout.entry.top, frame.console->Entry(), maps.ColorOf("panel_value"), TA_RIGHT | TA_TOP);
	}
	{
		const Selected font(context, m_Fonts[PanelFont]);
		Write(context, layout.entry.left, layout.entry.top + layout.text, frame.console->Title(), text);
	}
	const Selected font(context, m_Fonts[ButtonFont]);
	const char* const keys = frame.console->Keys();
	for (int i = 0; i < KEY_COUNT; ++i)
		button(layout.keys[i], keys[i] == ' ' ? std::string() : std::string(1, keys[i]), false);
	button(layout.clear, "CLEAR", false);
	button(layout.accept, "ACCEPT", false);
}

// ---- the instruments ------------------------------------------------------------------------

namespace
{

// The nearest things in Windows to the letters of the real ones.
const char* const VAISALA = "Tahoma";
const char* const CAMPBELL = "Arial";

const Color BACK = RGB(22, 24, 46), BRIGHT = RGB(255, 255, 255), FAINT = RGB(176, 180, 204), EDGE = RGB(96, 100, 140);

// Gives the width of the text.
int WriteLetters(HDC context, const char* face, long x, long y, int size, const std::string& text, Color color, UINT align)
{
	const HFONT font = CreateFontA(-size, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
		ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
	SIZE extent = {};
	{
		const Selected selected(context, font);
		SetTextColor(context, color);
		SetTextAlign(context, align | TA_BASELINE);
		TextOutA(context, x, y, text.c_str(), static_cast<int>(text.size()));
		GetTextExtentPoint32A(context, text.c_str(), static_cast<int>(text.size()), &extent);
	}
	DeleteObject(font);
	return extent.cx;
}

// The case of a Vaisala display in its night colours, with the bar at the top.
void DrawVaisala(HDC context, const std::string& title, const std::string& note)
{
	Fill(context, { 0, 0, 800, 600 }, EDGE);
	Fill(context, { 2, 2, 798, 598 }, BACK);
	Fill(context, { 2, 2, 798, 75 }, RGB(62, 60, 138));
	WriteLetters(context, VAISALA, 400, 54, 46, title, BRIGHT, TA_CENTER);
	WriteLetters(context, VAISALA, 782, 50, 28, note, FAINT, TA_RIGHT);
}

// After the Vaisala WID511.
void DrawFace(HDC context, const WindReadings& readings)
{
	const Color peg = RGB(62, 66, 98), varying = RGB(38, 104, 255), strip = RGB(92, 96, 128);
	const auto write = [&](long x, long y, int size, const std::string& text, Color color, UINT align)
	{
		WriteLetters(context, VAISALA, x, y, size, text, color, align);
	};
	const auto shape = [&](const std::vector<Point>& corners, Color color)
	{
		std::vector<POINT> points;
		for (const Point& corner : corners)
			points.push_back(Whole(corner));
		const HBRUSH brush = CreateSolidBrush(color);
		{
			const Pen pen(context, color);
			const Selected selected(context, brush);
			Polygon(context, points.data(), static_cast<int>(points.size()));
		}
		DeleteObject(brush);
	};

	DrawVaisala(context, readings.title, readings.note);

	const char* const names[4][2] = { { "10 MNM", "" }, { "2 AVG", "" }, { "10 MAX", "" }, { "2 HW/TW", "2 CW" } };
	const int tops[4] = { 144, 268, 393, 518 }, lefts[2] = { 13, 168 };
	for (int row = 0; row < 4; ++row)
		for (int column = 0; column < 2; ++column)
		{
			const RECT box = { lefts[column], tops[row], lefts[column] + 142, tops[row] + 70 };
			write(box.left, box.top - 11, 22, names[row][column], FAINT, TA_LEFT);
			write(box.right, box.top - 11, 22, column == 0 && row < 3 ? "\xB0" : "kt", FAINT, TA_RIGHT);
			{
				const Pen pen(context, EDGE, 2);
				Box(context, box);
			}
			// In the photograph the lowest and the highest are fainter than the others.
			write((box.left + box.right) / 2, box.top + 53, 48, readings.fields[row][column], row % 2 == 0 ? FAINT : BRIGHT, TA_CENTER);
		}

	const Point centre = { 555.0, 340.0 };
	const auto at = [&](double bearing, double radius)
	{
		return Point{ centre.x + radius * std::sin(bearing * RADIAN), centre.y - radius * std::cos(bearing * RADIAN) };
	};
	for (int bearing = 10; bearing <= 360; bearing += 10)
	{
		const bool varies = readings.from > 0 && (bearing - readings.from + 360) % 360 <= (readings.to - readings.from + 360) % 360;
		const Color color = bearing == std::lround(readings.arrow) ? BRIGHT : varies ? varying : peg;
		shape({ at(bearing - 4.0, 178.0), at(bearing + 4.0, 178.0), at(bearing + 4.0, 159.0), at(bearing - 4.0, 159.0) }, color);
		if (bearing % 30 == 0)
		{
			const Point number = at(bearing, 203.0);
			write(std::lround(number.x), std::lround(number.y) + 9, 24, Format("%02d", bearing / 10), FAINT, TA_CENTER);
		}
	}
	if (readings.runway >= 0.0)
	{
		// Along the runway from its middle, and across it.
		const auto on = [&](double along, double across)
		{
			const Point middle = at(readings.runway, along);
			return Point{ middle.x + across * std::cos(readings.runway * RADIAN), middle.y + across * std::sin(readings.runway * RADIAN) };
		};
		shape({ on(-128.0, -15.0), on(128.0, -15.0), on(128.0, 15.0), on(-128.0, 15.0) }, strip);
		if (readings.landing)
			for (int stripe = -2; stripe <= 2; ++stripe)
				shape({ on(-125.0, stripe * 6.0 - 1.5), on(-103.0, stripe * 6.0 - 1.5), on(-103.0, stripe * 6.0 + 1.5), on(-125.0, stripe * 6.0 + 1.5) }, BRIGHT);
	}
	if (readings.arrow >= 0.0)
		shape({ at(readings.arrow, 108.0), at(readings.arrow - 6.6, 154.0), at(readings.arrow + 6.6, 154.0) }, BRIGHT);

	Fill(context, { 491, 286, 620, 394 }, BACK);
	{
		const Pen pen(context, EDGE, 2);
		Box(context, { 491, 286, 620, 394 });
	}
	if (readings.direction.empty())
	{
		write(555, 356, 44, readings.speed, BRIGHT, TA_CENTER);
		return;
	}
	write(553, 330, 44, readings.direction, BRIGHT, TA_CENTER);
	if (readings.arrow >= 0.0)
		write(613, 324, 28, "\xB0", BRIGHT, TA_RIGHT);
	write(553, 383, 44, readings.speed, BRIGHT, TA_CENTER);
	write(613, 366, 20, "kt", FAINT, TA_RIGHT);
}

// After the Vaisala WID513, which is the one that shows temperature and pressure too.
void DrawFace(HDC context, const PressureReadings& readings)
{
	DrawVaisala(context, "PRESSURE", readings.note);
	const char* const names[3][2] = { { "Temperature", "QNH" }, { "Dewpoint", "QFE" }, { "Humidity", "TL" } };
	const char* const units[3][2] = { { "\xB0""C", "hPa" }, { "\xB0""C", "hPa" }, { "%", "" } };
	const int tops[3] = { 134, 294, 454 }, lefts[2] = { 24, 424 };
	for (int row = 0; row < 3; ++row)
		for (int column = 0; column < 2; ++column)
		{
			const RECT box = { lefts[column], tops[row], lefts[column] + 352, tops[row] + 116 };
			WriteLetters(context, VAISALA, box.left, box.top - 11, 26, names[row][column], FAINT, TA_LEFT);
			WriteLetters(context, VAISALA, box.right, box.top - 11, 26, units[row][column], FAINT, TA_RIGHT);
			{
				const Pen pen(context, EDGE, 2);
				Box(context, box);
			}
			WriteLetters(context, VAISALA, (box.left + box.right) / 2, box.top + 91, 92, readings.fields[row][column], BRIGHT, TA_CENTER);
		}
}

// After the pictures in the manual of the Campbell Scientific IRVR controller, with the line for
// the weather that Exeter had added.
void DrawFace(HDC context, const RvrReadings& readings, const std::string& airfield)
{
	const Color back = RGB(30, 30, 30);
	const auto write = [&](long x, long y, int size, const std::string& text, UINT align)
	{
		return WriteLetters(context, CAMPBELL, x, y, size, text, BRIGHT, align);
	};
	Fill(context, { 0, 0, 800, 600 }, RGB(72, 72, 72));
	Fill(context, { 2, 2, 798, 598 }, back);
	write(91, 54, 40, airfield, TA_LEFT);
	write(400, 54, 40, readings.runway, TA_CENTER);

	const char* const names[4] = { "TDZ", "MID", "END", "PW" };
	const int lines[4] = { 192, 295, 398, 506 }, size = 104;
	for (int row = 0; row < 4; ++row)
		write(225, lines[row] - 5, 36, names[row], TA_RIGHT);
	for (int row = 0; row < 3; ++row)
	{
		const RvrReadings::Point& point = readings.points[row];
		write(366, lines[row] - 38, 46, point.limit, TA_RIGHT);
		write(382, lines[row], size, point.value, TA_LEFT);
		write(676, lines[row] - 4, 96, point.trend, TA_CENTER);
	}
	// Long ones, as "+TSRAGR BCFG", get smaller letters.
	const int room = 480, wide = write(0, -200, size, readings.present, TA_LEFT);
	write(wide > 380 ? 495 : 438, lines[3], wide > room ? size * room / wide : size, readings.present, TA_CENTER);

	write(400, 576, 25, "metres", TA_RIGHT);
	write(712, 576, 32, readings.stamp, TA_RIGHT);
}

void AddText(std::vector<double>& key, const std::string& text)
{
	key.insert(key.end(), text.begin(), text.end());
	key.push_back(0.0);
}

} // namespace

// All of them have 800 by 600 pixels. They are drawn at twice the size and then shrunk, which
// makes the edges smooth.
void Painter::DrawInstrument(HDC context, const Frame& frame, Instrument instrument)
{
	const MapSet& maps = *frame.maps;
	const std::vector<std::string>& arrivals = frame.console->Arrivals();
	std::vector<double> key;		// what the picture depends on
	std::function<void(HDC)> draw;
	switch (instrument)
	{
	case Instrument::Wind:
	{
		const WindReadings readings = ReadingsOf(frame.status.wind, maps, arrivals);
		key = { readings.arrow, readings.runway, static_cast<double>(readings.from), static_cast<double>(readings.to) };
		for (const std::string& text : { readings.title, readings.note, readings.direction, readings.speed })
			AddText(key, text);
		for (const auto& row : readings.fields)
			for (const std::string& text : row)
				AddText(key, text);
		draw = [=](HDC large) { DrawFace(large, readings); };
		break;
	}
	case Instrument::Pressure:
	{
		const PressureReadings readings = ReadingsOf(frame.status.weather, maps);
		AddText(key, readings.note);
		for (const auto& row : readings.fields)
			for (const std::string& text : row)
				AddText(key, text);
		draw = [=](HDC large) { DrawFace(large, readings); };
		break;
	}
	case Instrument::Rvr:
	{
		const RvrReadings readings = ReadingsOf(frame.status.weather, maps, arrivals, frame.time);
		for (const std::string& text : { readings.runway, readings.present, readings.stamp })
			AddText(key, text);
		for (const RvrReadings::Point& point : readings.points)
			AddText(key, point.limit + " " + point.value + " " + point.trend);
		draw = [=, airfield = maps.airfieldName](HDC large) { DrawFace(large, readings, airfield); };
		break;
	}
	}

	const RECT place = PlaceOf(instrument, frame.layout.screen, frame.console->settings);
	const RECT area = { 0, 0, WidthOf(place), HeightOf(place) };
	PictureCache& cache = m_InstrumentCaches[static_cast<int>(instrument)];
	if (cache.Prepare(context, area, frame.maps, View(), key))
	{
		const HDC large = CreateCompatibleDC(context);
		const HBITMAP bitmap = CreateCompatibleBitmap(context, 1600, 1200);
		if (large != NULL && bitmap != NULL)
		{
			const Selected picture(large, bitmap);
			SetMapMode(large, MM_ANISOTROPIC);
			SetWindowExtEx(large, 800, 600, NULL);
			SetViewportExtEx(large, 1600, 1200, NULL);
			SetBkMode(large, TRANSPARENT);
			draw(large);
			SetMapMode(large, MM_TEXT);
			SetStretchBltMode(cache.Context(), HALFTONE);
			SetBrushOrgEx(cache.Context(), 0, 0, NULL);
			StretchBlt(cache.Context(), 0, 0, area.right, area.bottom, large, 0, 0, 1600, 1200, SRCCOPY);
		}
		DeleteObject(bitmap);
		DeleteDC(large);
	}
	if (cache.Context() != NULL)
		BitBlt(context, place.left, place.top, area.right, area.bottom, cache.Context(), 0, 0, SRCCOPY);
}

// ---- the settings window --------------------------------------------------------------------

void Painter::DrawWindow(HDC context, const Frame& frame)
{
	const MapSet& maps = *frame.maps;
	const SettingsWindow::Place place = frame.window->PlaceOn(frame.layout.screen);
	const std::vector<SettingsWindow::Row> rows = SettingsWindow::Rows(frame.console->settings);
	const Clip clip(context, place.whole);
	const int size = place.text;
	const auto middle = [&](const RECT& area) { return (area.top + area.bottom) / 2 - size * 9 / 16; };

	Fill(context, place.whole, maps.ColorOf("background"));
	{
		const Selected font(context, m_Fonts[WindowBoldFont]);
		Write(context, place.title.left + size, middle(place.title), "DISPLAY SETTINGS", maps.ColorOf("panel_data"));
	}
	const Selected font(context, m_Fonts[WindowFont]);
	for (std::size_t i = 0; i < rows.size() && i < place.rows.size(); ++i)
	{
		const SettingsWindow::Row& row = rows[i];
		const SettingsWindow::RowPlace& at = place.rows[i];
		Write(context, at.name.left, middle(at.name), row.name, maps.ColorOf("panel_text"));
		Write(context, (at.value.left + at.value.right) / 2, middle(at.value), row.value, maps.ColorOf("panel_value"), TA_CENTER | TA_TOP);
		DrawButton(context, maps, at.less, row.number ? "-" : "<", size, false, !row.less);
		DrawButton(context, maps, at.more, row.number ? "+" : ">", size, false, !row.more);
	}
	DrawButton(context, maps, place.reset, "RESET", size, false);
	DrawButton(context, maps, place.close, "CLOSE", size, false);

	const Pen line(context, maps.ColorOf("panel_line"), 2);
	Line(context, place.title.left, place.title.bottom, place.title.right, place.title.bottom);
	const RECT edge = { place.whole.left + 1, place.whole.top + 1, place.whole.right, place.whole.bottom };
	Box(context, edge);
}

} // namespace ESRDS1600
