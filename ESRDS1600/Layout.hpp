#pragma once

#include "Settings.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ESRDS1600
{

inline int WidthOf(const RECT& area) { return static_cast<int>(area.right - area.left); }
inline int HeightOf(const RECT& area) { return static_cast<int>(area.bottom - area.top); }

const int FLAG_COUNT = 5;
const int CELL_COUNT = 16;
const int KEY_COUNT = 12;
const int FILTER_ROWS = 20;		// of the filter page
const int FILTER_COLUMNS = 4;

// Where the parts of the display are. As on the real one, the panel is three squares: the inset, the
// status and the menu. On a wide screen they are on one side from top to bottom, and on a tall one
// side by side along the bottom. The map fills the whole screen behind them.
//
// Some airports have only the status, as a box in the lower right corner, and a page in the upper left
// one, which is the inset here. The menu then opens above the box.
struct Layout
{
	RECT screen = {};		// all the room there is
	RECT area = {};			// the display, which may be narrower
	RECT map = {};			// what the range is measured in
	RECT panel = {};		// all three, or the box
	RECT inset = {};		// what is not there is empty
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
	bool box = false;
	int text = 14;				// height of the panel's text
	int textHeight = 0;			// of the map, that its own text is sized by

	// On the filter page, which takes the place of the inset. Measured in the picture of an RDS1600.
	RECT FilterCell(int row, int column) const
	{
		const double edges[FILTER_COLUMNS + 1] = { 0.0225, 0.3025, 0.5725, 0.795, 1.0 };
		const int width = WidthOf(inset), height = HeightOf(inset);
		return { inset.left + std::lround(width * edges[column]), inset.top + std::lround(height * (0.01 + 0.0475 * row)),
			inset.left + std::lround(width * edges[column + 1]), inset.top + std::lround(height * (0.01 + 0.0475 * (row + 1))) };
	}

	// The panel in one piece, or what there is of it.
	std::vector<RECT> Pieces() const
	{
		std::vector<RECT> pieces = { panel };
		if (box)
			for (const RECT& piece : { inset, prompt, menu })
				if (WidthOf(piece) > 0 && HeightOf(piece) > 0)
					pieces.push_back(piece);
		return pieces;
	}

	bool IsOnPanel(POINT point) const
	{
		for (const RECT& piece : Pieces())
			if (PtInRect(&piece, point))
				return true;
		return false;
	}

	bool TouchesPanel(const RECT& other) const
	{
		RECT common;
		for (const RECT& piece : Pieces())
			if (IntersectRect(&common, &piece, &other))
				return true;
		return false;
	}

	POINT Centre() const { return { (map.left + map.right) / 2, (map.top + map.bottom) / 2 }; }

	// Pixels from the centre of the map to its nearest edge.
	double Radius() const { return std::max(1, std::min(WidthOf(map), HeightOf(map))) / 2.0; }
};

// Larger text makes its part of the panel larger, at the cost of the inset. The menu stays as it is.
// Where there is only a box, all of it grows, and the menu is there while it is open.
inline Layout MakeLayout(const RECT& screen, const Settings& settings = Settings(), bool menu = false)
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
	if (settings.panel == PanelPlace::Box)
	{
		layout.box = true;
		const int side = std::min(width, height);
		const LONG wide = std::min<LONG>(width / 2, std::max(230L, std::lround(side * 0.25 * scale)));
		const LONG high = std::min<LONG>(height / 2, wide * 4 / 5);
		layout.text = std::clamp(static_cast<int>(std::lround(wide * 0.056)), 9, 64);
		layout.panel = { area.right - wide, area.bottom - high, area.right, area.bottom };
		if (settings.insetPlace != InsetPlace::Nothing)
			layout.inset = { area.left, area.top, area.left + std::min<LONG>(width / 2, wide * 11 / 10), area.top + std::min<LONG>(height / 2, wide * 5 / 4) };
		if (menu)
		{
			const LONG square = std::min<LONG>({ width / 2, height - high - layout.text * 3, std::max(wide, std::max<LONG>(250, side / 3)) });
			layout.menu = { area.right - square, layout.panel.top - square, area.right, layout.panel.top };
			layout.prompt = { layout.menu.left, layout.menu.top - layout.text * 3, area.right, layout.menu.top };
		}
		text = layout.panel;
	}
	else if (layout.tall)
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
		const int wide = std::min(width / 2, std::max(usual, needed));
		const bool right = settings.panel == PanelPlace::Right;
		if (right)
			layout.panel.left = area.right - wide;
		else
			layout.panel.right = area.left + wide;
		// At 16:10 the panel hides so much of the display that its middle looks off centre. All of the
		// range still fits beside the panel. On the whole of a wide screen the middle is that of the screen.
		if (settings.monitor)
			(right ? layout.map.right : layout.map.left) = right ? layout.panel.left : layout.panel.right;
		const double edge = (2.0 - scale) / 3.0;
		layout.inset = part(layout.panel, 0.0, 0.0, 1.0, edge);
		text = part(layout.panel, 0.0, edge, 1.0, 2.0 / 3.0);
		layout.menu = part(layout.panel, 0.0, 2.0 / 3.0, 1.0, 1.0);
	}

	layout.textHeight = HeightOf(layout.map);
	layout.status = part(text, 0.0, 0.0, 1.0, layout.box ? 0.80 : 0.57);
	const RECT row = layout.box ? part(text, 0.0, 0.80, 1.0, 0.895) : part(text, 0.0, 0.57, 1.0, 0.635);
	const double flagEdges[FLAG_COUNT + 1] = { 0.015, 0.16, 0.36, 0.555, 0.73, 0.985 };
	for (int i = 0; i < FLAG_COUNT; ++i)
		layout.flags[i] = part(row, flagEdges[i], 0.0, flagEdges[i + 1], 1.0);
	if (layout.box)
		layout.message = part(text, 0.0, 0.90, 1.0, 1.0);
	else
	{
		layout.message = part(text, 0.015, 0.635, 0.985, 0.865);
		layout.prompt = part(text, 0.0, 0.865, 1.0, 1.0);
		layout.text = std::clamp(static_cast<int>(std::lround(std::min(HeightOf(text), WidthOf(text)) * 0.054)), 9, 64);
	}
	if (WidthOf(layout.menu) == 0)
		return layout;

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

// The same, above the chat of EuroScope. The panel has to fit in what the chat leaves, but the text on
// the map stays as large as it is without the chat.
inline Layout MakeLayoutAbove(LONG chat, const RECT& screen, const Settings& settings, bool menu)
{
	RECT above = screen;
	above.bottom = std::min(chat, screen.bottom);
	Layout layout = MakeLayout(above, settings, menu);
	layout.textHeight = MakeLayout(screen, settings, menu).textHeight;
	return layout;
}

} // namespace ESRDS1600
