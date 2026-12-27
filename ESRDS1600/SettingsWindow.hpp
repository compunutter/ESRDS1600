#pragma once

#include "Settings.hpp"

#include <windows.h>

#include <string>
#include <vector>

namespace ESRDS1600
{

// The window that ".rds settings" opens: what is in it, where that is, and what a click does. Its
// own size does not follow the settings, so that a button stays under the mouse.
class SettingsWindow
{
public:
	struct Row
	{
		std::string name, value;
		bool number = false;			// has an end to either side, otherwise it goes round
		bool less = true, more = true;	// not at that end yet
	};

	struct RowPlace
	{
		RECT name = {}, less = {}, value = {}, more = {};
	};

	struct Place
	{
		RECT whole = {}, title = {}, reset = {}, close = {};
		std::vector<RowPlace> rows;
		int text = 12;
	};

	bool open = false;

	static std::vector<Row> Rows(const Settings& settings);
	static void Step(Settings& settings, std::size_t row, int direction);
	// To those that a new display has at the airport.
	static void Reset(Settings& settings, const Settings& usual);

	// Always wholly on the screen, as far as it fits.
	Place PlaceOn(const RECT& screen) const;
	bool Covers(const RECT& screen, POINT point) const;
	void MoveTo(const RECT& screen, POINT corner);
	void Click(const RECT& screen, POINT point, Settings& settings, const Settings& usual = Settings());

private:
	POINT m_Moved = {};		// from where it opens
};

} // namespace ESRDS1600
