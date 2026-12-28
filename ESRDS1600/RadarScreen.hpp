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

class CESRDS1600Plugin;

// One open display. Passes what happens in EuroScope to the console and the painter, and
// carries out what they ask for.
class CExeterScreen : public EuroScopePlugIn::CRadarScreen
{
public:
	// For an airport, unless the .asr says that it is for another. A display of the type that was for
	// Exeter alone need not say so there.
	CExeterScreen(CESRDS1600Plugin& plugin, const std::string& airport, bool exeter);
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
	virtual void OnFunctionCall(int FunctionId, const char* sItemString, POINT Pt, RECT Area);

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
	ESRDS1600::Layout CurrentLayout();
	ESRDS1600::View CurrentView();
	void RegisterObjects();
	void RegisterAround(int type, const char* id, const RECT& area, const std::vector<RECT>& holes);
	void FollowPointer();
	void FollowSelection();
	std::string AircraftAt(POINT point) const;
	bool OnPanel(POINT point) const;
	bool OnButtons(POINT point) const;
	bool IsInstrument(POINT point, ESRDS1600::Instrument& instrument) const;
	void Raise(ESRDS1600::Instrument instrument);
	bool IsCovered(POINT point) const;
	void Press(POINT point, int button);
	void ClickWindow(POINT point, int button);
	void ClickPanel(POINT point, int button);
	void ClickMap(POINT point, int button);
	void CarryOut(POINT point);
	void GiveOrder(const ESRDS1600::Request& request, POINT point);
	void Popup(const std::string& callsign, int item, int function, POINT point);
	void MoveView(const ESRDS1600::GeoPoint& centre, double range);
	void FollowZoom(const ESRDS1600::Layout& layout, const ESRDS1600::View& view);

	CESRDS1600Plugin& m_Plugin;
	std::string m_Airport;				// ICAO code
	std::string m_StoredAirport;		// what EuroScope has of it
	std::shared_ptr<const ESRDS1600::MapSet> m_Maps;
	ESRDS1600::Console m_Console;
	ESRDS1600::Painter m_Painter;
	ESRDS1600::SettingsWindow m_Window;
	std::vector<ESRDS1600::Instrument> m_Stack = { ESRDS1600::Instrument::Wind, ESRDS1600::Instrument::Pressure, ESRDS1600::Instrument::Rvr };	// the last is on top
	ESRDS1600::CrossCursor m_Cursor;
	ESRDS1600::Layout m_Layout;
	ESRDS1600::View m_View;
	ESRDS1600::GeoPoint m_Centre;		// to be put back in the middle of the map after a zoom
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
