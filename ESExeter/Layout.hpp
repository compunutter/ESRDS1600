#pragma once

#include "Settings.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>

namespace ESExeter
{

inline int WidthOf(const RECT& area) { return static_cast<int>(area.right - area.left); }
inline int HeightOf(const RECT& area) { return static_cast<int>(area.bottom - area.top); }

const int FLAG_COUNT = 5;
const int CELL_COUNT = 16;
const int KEY_COUNT = 12;
const int FILTER_ROWS = 20;		// of the filter page
const int FILTER_COLUMNS = 4;

// Where the parts of the display are. As on the real one, the panel is three squares: the inset, the
// status and the menu. On a wide screen they are on the left from top to bottom, and on a tall one
// side by side along the bottom. The map fills the whole screen behind them.
struct Layout
{
	RECT screen = {};		// all the room there is
	RECT area = {};			// the display, which may be narrower
	RECT map = {};			// what the range is measured in
	RECT panel = {};
	RECT inset = {};
	RECT status = {};
	RECT message = {};
	RECT prompt = {};
	RECT menu = {};
	RECT flags[FLAG_COUNT] = {};
	RECT cells[CELL_COUNT] = {};
	RECT keys[KEY_COUNT] = {};	// 7 8 9, 4 5 6, 1 2 3, 0 blank point
	RECT entry = {};
	RECT clear = {};
	RECT accept = {};
	bool tall = false;
	int text = 14;				// height of the panel's text

	// On the filter page, which takes the place of the inset. Measured in the picture of an RDS1600.
	RECT FilterCell(int row, int column) const
	{
		const double edges[FILTER_COLUMNS + 1] = { 0.0225, 0.3025, 0.5725, 0.795, 1.0 };
		const int width = WidthOf(inset), height = HeightOf(inset);
		return { inset.left + std::lround(width * edges[column]), inset.top + std::lround(height * (0.01 + 0.0475 * row)),
			inset.left + std::lround(width * edges[column + 1]), inset.top + std::lround(height * (0.01 + 0.0475 * (row + 1))) };
	}

	POINT Centre() const { return { (map.left + map.right) / 2, (map.top + map.bottom) / 2 }; }

	// Pixels from the centre of the map to its nearest edge.
	double Radius() const { return std::max(1, std::min(WidthOf(map), HeightOf(map))) / 2.0; }
};

// Larger text makes its part of the panel larger, at the cost of the inset. The menu stays as it is.
inline Layout MakeLayout(const RECT& screen, const Settings& settings = Settings())
{
	Layout layout;
	layout.screen = layout.area = screen;
	layout.tall = HeightOf(screen) > WidthOf(screen);
	if (settings.monitor)
	{
		const double shape = layout.tall ? 0.625 : 1.6;
		const LONG wide = std::min<LONG>(WidthOf(screen), std::lround(HeightOf(screen) * shape));
		const LONG high = std::min<LONG>(HeightOf(screen), std::lround(WidthOf(screen) / shape));
		layout.area.left += (WidthOf(screen) - wide) / 2;
		layout.area.top += (HeightOf(screen) - high) / 2;
		layout.area.right = layout.area.left + wide;
		layout.area.bottom = layout.area.top + high;
	}
	const RECT& area = layout.area;
	layout.map = layout.panel = area;
	const int width = WidthOf(area), height = HeightOf(area);
	const double scale = settings.panelText / 100.0;

	const auto part = [](const RECT& whole, double left, double top, double right, double bottom)
	{
		const double w = WidthOf(whole), h = HeightOf(whole);
		return RECT{ whole.left + static_cast<LONG>(w * left + 0.5), whole.top + static_cast<LONG>(h * top + 0.5),
			whole.left + static_cast<LONG>(w * right + 0.5), whole.top + static_cast<LONG>(h * bottom + 0.5) };
	};

	RECT text;		// status, flags, message and prompt, which stay together
	if (layout.tall)
	{
		const LONG strip = std::max(std::min(height / 2, 200), std::min(width / 3, height * 3 / 10));
		layout.map.bottom = layout.panel.top = area.bottom - std::min<LONG>(height / 2, std::lround(strip * scale));
		const double edge = (2.0 - scale) / 3.0;
		layout.inset = part(layout.panel, 0.0, 0.0, edge, 1.0);
		text = part(layout.panel, edge, 0.0, 2.0 / 3.0, 1.0);
		layout.menu = part(layout.panel, 2.0 / 3.0, 0.0, 1.0, 1.0);
	}
	else
	{
		const int usual = std::max(250, std::min(width / 3, height / 3));
		// Text that has grown taller needs more room to the side as well.
		const int needed = static_cast<int>(height / 3.0 * scale);
		layout.panel.right = area.left + std::min(width / 2, std::max(usual, needed));
		// At 16:10 the panel hides so much of the display that its middle looks off centre. All of the
		// range still fits beside the panel. On the whole of a wide screen the middle is that of the screen.
		if (settings.monitor)
			layout.map.left = layout.panel.right;
		const double edge = (2.0 - scale) / 3.0;
		layout.inset = part(layout.panel, 0.0, 0.0, 1.0, edge);
		text = part(layout.panel, 0.0, edge, 1.0, 2.0 / 3.0);
		layout.menu = part(layout.panel, 0.0, 2.0 / 3.0, 1.0, 1.0);
	}

	layout.status = part(text, 0.0, 0.0, 1.0, 0.57);
	const RECT row = part(text, 0.0, 0.57, 1.0, 0.635);
	const double flagEdges[FLAG_COUNT + 1] = { 0.015, 0.16, 0.36, 0.555, 0.73, 0.985 };
	for (int i = 0; i < FLAG_COUNT; ++i)
		layout.flags[i] = part(row, flagEdges[i], 0.0, flagEdges[i + 1], 1.0);
	layout.message = part(text, 0.015, 0.635, 0.985, 0.865);
	layout.prompt = part(text, 0.0, 0.865, 1.0, 1.0);
	layout.text = std::clamp(static_cast<int>(std::lround(std::min(HeightOf(text), WidthOf(text)) * 0.054)), 9, 64);

	for (int i = 0; i < CELL_COUNT; ++i)
		layout.cells[i] = part(layout.menu, (i % 4) / 4.0, (i / 4) / 4.0, (i % 4 + 1) / 4.0, (i / 4 + 1) / 4.0);

	const RECT keypad = part(layout.menu, 0.11, 0.30, 0.65, 0.94);
	for (int i = 0; i < KEY_COUNT; ++i)
		layout.keys[i] = part(keypad, (i % 3) / 3.0, (i / 3) / 4.0, (i % 3 + 1) / 3.0, (i / 3 + 1) / 4.0);
	layout.entry = part(layout.menu, 0.05, 0.03, 0.95, 0.27);
	layout.clear = part(layout.menu, 0.74, 0.36, 0.95, 0.60);
	layout.accept = part(layout.menu, 0.74, 0.68, 0.95, 0.92);
	return layout;
}

} // namespace ESExeter
