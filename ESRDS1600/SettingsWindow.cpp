#include "SettingsWindow.hpp"

#include <algorithm>

namespace ESRDS1600
{
namespace
{

const int STEP = 10;		// percent

struct Size
{
	const char* name;
	int Settings::*percent;
	int smallest, largest;
};

const Size SIZES[] = {
	{ "Panel text", &Settings::panelText, SMALLEST_PANEL_TEXT, LARGEST_PANEL_TEXT },
	{ "Map text", &Settings::mapText, SMALLEST_TEXT, LARGEST_TEXT },
	{ "Label text", &Settings::labelText, SMALLEST_TEXT, LARGEST_TEXT },
	{ "Weather size", &Settings::windSize, SMALLEST_INSTRUMENT, LARGEST_INSTRUMENT } };

struct Choice
{
	const char* name;
	bool Settings::*chosen;
	const char* no;
	const char* yes;
};

const Choice CHOICES[] = {
	{ "Text edges", &Settings::smooth, "SHARP", "SMOOTH" },
	{ "Cursor", &Settings::cross, "ARROW", "CROSS" },
	{ "Clutter", &Settings::clutter, "OFF", "ON" },
	{ "Screen", &Settings::monitor, "FULL", "16:10" },
	{ "Wind", &Settings::wind, "OFF", "ON" },
	{ "Pressure", &Settings::pressure, "OFF", "ON" },
	{ "RVR", &Settings::rvr, "OFF", "ON" },
	{ "Compass", &Settings::compass, "OFF", "ON" } };

const char* const PANELS[] = { "LEFT", "RIGHT", "BOX" };
const int PANEL_CHOICES = sizeof PANELS / sizeof PANELS[0];

const std::size_t SIZE_COUNT = sizeof SIZES / sizeof SIZES[0], CHOICE_COUNT = sizeof CHOICES / sizeof CHOICES[0];

} // namespace

std::vector<SettingsWindow::Row> SettingsWindow::Rows(const Settings& settings)
{
	std::vector<Row> rows = { { "Font", FONTS[settings.font] } };
	for (const Size& size : SIZES)
	{
		const int percent = settings.*size.percent;
		rows.push_back({ size.name, std::to_string(percent) + "%", true, percent > size.smallest, percent < size.largest });
	}
	for (const Choice& choice : CHOICES)
		rows.push_back({ choice.name, settings.*choice.chosen ? choice.yes : choice.no });
	rows.push_back({ "Panel", PANELS[static_cast<int>(settings.panel)] });
	return rows;
}

void SettingsWindow::Step(Settings& settings, std::size_t row, int direction)
{
	if (row == 0)
		settings.font = (settings.font + direction + FONT_CHOICES) % FONT_CHOICES;
	else if (row <= SIZE_COUNT)
	{
		const Size& size = SIZES[row - 1];
		settings.*size.percent = std::clamp(settings.*size.percent + direction * STEP, size.smallest, size.largest);
	}
	else if (row <= SIZE_COUNT + CHOICE_COUNT)
	{
		bool& chosen = settings.*CHOICES[row - 1 - SIZE_COUNT].chosen;
		chosen = !chosen;
	}
	else if (row == 1 + SIZE_COUNT + CHOICE_COUNT)
		settings.panel = static_cast<PanelPlace>((static_cast<int>(settings.panel) + direction + PANEL_CHOICES) % PANEL_CHOICES);
}

void SettingsWindow::Reset(Settings& settings, const Settings& usual)
{
	settings.font = usual.font;
	settings.panel = usual.panel;
	for (const Size& size : SIZES)
		settings.*size.percent = usual.*size.percent;
	for (const Choice& choice : CHOICES)
		settings.*choice.chosen = usual.*choice.chosen;
	for (const InstrumentSettings& instrument : INSTRUMENTS)
	{
		settings.*instrument.x = usual.*instrument.x;
		settings.*instrument.y = usual.*instrument.y;
	}
}

SettingsWindow::Place SettingsWindow::PlaceOn(const RECT& screen) const
{
	const LONG width = screen.right - screen.left, height = screen.bottom - screen.top;
	const std::size_t count = 2 + SIZE_COUNT + CHOICE_COUNT;
	Place place;
	place.text = std::clamp(static_cast<int>(std::min(width, height) / 62), 12, 26);
	const LONG unit = place.text;
	const LONG wide = unit * 23, high = unit * (2 * static_cast<LONG>(count) + 6);
	// At first over the right of the map, clear of the panel.
	const LONG left = std::clamp(screen.left + (width - wide) * 2 / 3 + m_Moved.x, screen.left, std::max(screen.left, screen.right - wide));
	const LONG top = std::clamp(screen.top + (height - high) / 5 + m_Moved.y, screen.top, std::max(screen.top, screen.bottom - high));
	place.whole = { left, top, left + wide, top + high };
	place.title = { left, top, left + wide, top + unit * 2 };
	LONG y = place.title.bottom + unit / 2;
	for (std::size_t i = 0; i < count; ++i, y += unit * 2)
	{
		const LONG upper = y + unit / 8, lower = y + unit * 2 - unit / 8;
		place.rows.push_back({ { left + unit, upper, left + unit * 9, lower }, { left + unit * 9, upper, left + unit * 23 / 2, lower },
			{ left + unit * 23 / 2, upper, left + unit * 39 / 2, lower }, { left + unit * 39 / 2, upper, left + unit * 22, lower } });
	}
	const LONG upper = y + unit * 3 / 4, lower = upper + unit * 2;
	place.reset = { left + unit, upper, left + unit * 8, lower };
	place.close = { left + unit * 15, upper, left + unit * 22, lower };
	return place;
}

bool SettingsWindow::Covers(const RECT& screen, POINT point) const
{
	return open && PtInRect(&PlaceOn(screen).whole, point);
}

void SettingsWindow::MoveTo(const RECT& screen, POINT corner)
{
	m_Moved = {};
	const RECT usual = PlaceOn(screen).whole;
	m_Moved = { corner.x - usual.left, corner.y - usual.top };
	// What is beyond the edge is forgotten, or it would have to be dragged back first.
	const RECT now = PlaceOn(screen).whole;
	m_Moved = { now.left - usual.left, now.top - usual.top };
}

void SettingsWindow::Click(const RECT& screen, POINT point, Settings& settings, const Settings& usual)
{
	const Place place = PlaceOn(screen);
	if (PtInRect(&place.reset, point))
		Reset(settings, usual);
	else if (PtInRect(&place.close, point))
		open = false;
	for (std::size_t i = 0; i < place.rows.size(); ++i)
	{
		if (PtInRect(&place.rows[i].less, point))
			Step(settings, i, -1);
		else if (PtInRect(&place.rows[i].more, point))
			Step(settings, i, 1);
	}
}

} // namespace ESRDS1600
