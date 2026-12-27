#pragma once

#include "Console.hpp"
#include "CrossCursor.hpp"
#include "Layout.hpp"
#include "Painter.hpp"
#include "SettingsWindow.hpp"

#include <windows.h>

#include "EuroScopePlugIn.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

class CESExeterPlugin;

// One open display. Passes what happens in EuroScope to the console and the painter, and
// carries out what they ask for.
class CExeterScreen : public EuroScopePlugIn::CRadarScreen
{
public:
	// For an airport, unless the .asr says that it is for another. A display of the type that was for
	// Exeter alone need not say so there.
	CExeterScreen(CESExeterPlugin& plugin, const std::string& airport, bool exeter);
	virtual ~CExeterScreen();

	virtual void OnAsrContentLoaded(bool Loaded);
	virtual void OnAsrContentToBeSaved(void);
	virtual void OnAsrContentToBeClosed(void);
	virtual void OnRefresh(HDC hDC, int Phase);
	virtual void OnClickScreenObject(int ObjectType, const char* sObjectId, POINT Pt, RECT Area, int Button);
	virtual void OnDoubleClickScreenObject(int ObjectType, const char* sObjectId, POINT Pt, RECT Area, int Button);
	virtual void OnButtonDownScreenObject(int ObjectType, const char* sObjectId, POINT Pt, RECT Area, int Button);
	virtual void OnMoveScreenObject(int ObjectType, const char* sObjectId, POINT Pt, RECT Area, bool Released);
	virtual bool OnCompileCommand(const char* sCommandLine);

	// Several times a second.
	void OnTick();

	bool WantsDirectionFinder() const { return m_Console.settings.df; }

	const std::string& Airport() const { return m_Airport; }
	int MapNumber() const { return m_Console.settings.map; }
	// After a change of the maps, or when another one is chosen in the map editor.
	void ShowMap(int number);

	// Before the plugin is unloaded.
	void ReleaseCursor() { m_Cursor.Release(); }

private:
	bool IsShowing() const;
	void TakeMaps();
	void SetAirport(const std::string& airport);
	void StoreSettings(bool all);
	ESExeter::Layout CurrentLayout();
	ESExeter::View CurrentView();
	void RegisterObjects();
	void RegisterAround(int type, const char* id, const RECT& area, const std::vector<RECT>& holes);
	void FollowPointer();
	void FollowSelection();
	std::string AircraftAt(POINT point) const;
	bool OnPanel(POINT point) const;
	bool OnButtons(POINT point) const;
	bool IsInstrument(POINT point, ESExeter::Instrument& instrument) const;
	void Raise(ESExeter::Instrument instrument);
	bool IsCovered(POINT point) const;
	void Press(POINT point, int button);
	void ClickWindow(POINT point, int button);
	void ClickPanel(POINT point, int button);
	void ClickMap(POINT point, int button);
	void CarryOut(POINT point);
	void GiveOrder(const ESExeter::Request& request, POINT point);
	void Popup(const std::string& callsign, int item, int function, POINT point);
	void MoveView(const ESExeter::GeoPoint& centre, double range);
	void FollowZoom(const ESExeter::Layout& layout, const ESExeter::View& view);

	CESExeterPlugin& m_Plugin;
	std::string m_Airport;				// ICAO code
	std::string m_StoredAirport;		// what EuroScope has of it
	std::shared_ptr<const ESExeter::MapSet> m_Maps;
	ESExeter::Console m_Console;
	ESExeter::Painter m_Painter;
	ESExeter::SettingsWindow m_Window;
	std::vector<ESExeter::Instrument> m_Stack = { ESExeter::Instrument::Wind, ESExeter::Instrument::Pressure, ESExeter::Instrument::Rvr };	// the last is on top
	ESExeter::CrossCursor m_Cursor;
	ESExeter::Layout m_Layout;
	ESExeter::View m_View;
	ESExeter::GeoPoint m_Centre;		// to be put back in the middle of the map after a zoom
	bool m_Zoomed = false;
	POINT m_Pointer = {};
	bool m_HasPointer = false;
	std::string m_Under;
	std::string m_LastSelection;		// EuroScope's own
	ULONGLONG m_LastRefresh = 0;
	ULONGLONG m_DoubleTime = 0;			// of a double click that a click may still follow
	LONG m_DoubleMessage = 0;			// the Windows messages that they came with
	LONG m_ClickMessage = 0;
	bool m_Drawn = false;				// there has been a whole picture
	bool m_NewDisplay = false;			// has not been given its range and centre yet
	std::vector<std::pair<std::string, std::string>> m_Stored;		// what EuroScope has of the settings
};
