#pragma once

#include "Airports.hpp"
#include "Alerts.hpp"
#include "DirectionFinder.hpp"
#include "MapEditor.hpp"
#include "MapSet.hpp"
#include "Traffic.hpp"
#include "Updates.hpp"

#include <windows.h>

#include "EuroScopePlugIn.h"

#include <future>
#include <map>
#include <memory>
#include <string>
#include <vector>

class CExeterScreen;

// What all displays share: the sector file, the direction finder, and for each airport that has a display
// its maps, its traffic and its weather.
class CESRDS1600Plugin : public EuroScopePlugIn::CPlugIn
{
public:
	CESRDS1600Plugin();
	virtual ~CESRDS1600Plugin();

	virtual EuroScopePlugIn::CRadarScreen* OnRadarScreenCreated(const char* sDisplayName, bool NeedRadarContent,
		bool GeoReferenced, bool CanBeSaved, bool CanBeCreated);
	virtual void OnNewMetarReceived(const char* sStation, const char* sFullMetar);
	virtual void OnRadarTargetPositionUpdate(EuroScopePlugIn::CRadarTarget RadarTarget);
	virtual void OnAirportRunwayActivityChanged(void);
	virtual bool OnCompileCommand(const char* sCommandLine);
	virtual void OnTimer(int Counter);
	virtual void OnFunctionCall(int FunctionId, const char* sItemString, POINT Pt, RECT Area);

	// Those that there is a map file for, inside the plugin or beside it, by their codes.
	std::vector<ESRDS1600::AirportName> Airports() const;
	// Of a new display that is not for Exeter: the airport that the profile is for by its name.
	std::string UsualAirport() const;
	// Whether there can be a display for it, with a map file or without one.
	bool IsAirport(const std::string& airport) const;

	std::shared_ptr<const ESRDS1600::MapSet> Maps(const std::string& airport);
	const ESRDS1600::Traffic& CurrentTraffic(const std::string& airport);
	ESRDS1600::Status CurrentStatus(const std::string& airport) const;
	// The runways of the airport that are set in EuroScope as in use for arrivals.
	const std::vector<std::string>& Arrivals(const std::string& airport);
	std::vector<std::string> Transmitting() const { return m_DirectionFinder.Transmitting(); }

	// The next look at the traffic gets it from EuroScope again.
	void TrafficChanged();

	void Forget(CExeterScreen* screen);

	// Opens the map editor for this display.
	void EditMaps(CExeterScreen& screen);

	// Lets the user set the QFE of an airport, in a menu of EuroScope.
	void OpenQfeMenu(const std::string& airport, POINT point);

	// In the message window of EuroScope.
	void Tell(const std::string& message, const char* about = "Maps");

private:
	// The map file and the changes of the user to it.
	struct Definitions
	{
		std::string text;
		std::vector<ESRDS1600::MapPlan> originals, plans;
		int originalQfe = -1, qfe = -1;		// of the map file, and of the user when that is another
		unsigned long long stamp = 0;	// of the file with the changes
	};

	struct Made
	{
		Definitions definitions;
		std::shared_ptr<const ESRDS1600::MapSet> maps;		// made from them
	};

	struct Loaded
	{
		std::map<std::string, Made> airports;
		std::shared_ptr<const ESRDS1600::SectorData> sector;
		std::string message;		// for the user, when there is something to say
	};

	struct Airport
	{
		Made made;
		std::vector<std::string> arrivals;
		ESRDS1600::Traffic traffic;
		ULONGLONG trafficTime = 0;
		bool trafficMoved = true;
	};

	struct Report		// a METAR
	{
		int qnh = 0;
		std::string time;		// of the last one that had a QNH
		ESRDS1600::Wind wind;
		ESRDS1600::Weather weather;
	};

	static Definitions ReadDefinitions(const std::string& airport);
	static Made Make(const std::string& airport, const ESRDS1600::SectorData* sector);
	static std::shared_ptr<const ESRDS1600::MapSet> BuildMaps(const Definitions& definitions, const ESRDS1600::SectorData* sector);
	Airport& Use(const std::string& airport);
	void ShowInEditor();
	void ChangeMaps(const std::vector<ESRDS1600::MapPlan>& plans);
	void ChangeQfe(int qfe);
	// Gives what there is to say to the user, which is nothing when all went well.
	std::string SaveChanges(const std::string& airport, const std::vector<ESRDS1600::MapPlan>& plans, int qfe);
	static void CALLBACK Tick(HWND window, UINT message, UINT_PTR timer, DWORD time);
	void OnTick();
	void LookUpRunways();
	void LoadMaps(bool tell);
	void ChooseSector(const std::string& given);
	bool RunUpdate(const std::string& given);
	void TellUpdate();

	std::vector<CExeterScreen*> m_Screens;
	std::map<std::string, Airport> m_Airports;		// those that there has been a display for
	std::shared_ptr<const ESRDS1600::SectorData> m_Sector;		// null when there is no sector file
	std::future<Loaded> m_Loading;
	bool m_LoadAgain = false;		// asked for while loading
	ESRDS1600::MapEditor m_Editor;
	CExeterScreen* m_Edited = NULL;	// the display that the map editor was opened from
	std::string m_EditedAirport;	// that the editor has the maps of
	// EuroScope may tell both the plugin and the display what was chosen, so each step counts once.
	enum class QfeStep { None, Menu, Entry };
	QfeStep m_QfeStep = QfeStep::None;
	std::string m_QfeAirport;		// that the menu was opened for
	POINT m_QfePoint = {};
	std::map<std::string, Report> m_Reports;		// by station
	ULONGLONG m_RunwaysTime = 0;	// when they were looked up; 0 is not yet
	ESRDS1600::DirectionFinder m_DirectionFinder;
	UINT_PTR m_Timer = 0;
	ESRDS1600::UpdateCheck m_Update;
	bool m_Started = false;			// EuroScope has, so its settings are there
	bool m_UpdateAsked = false;		// the user wants to know, whatever the answer is
};
