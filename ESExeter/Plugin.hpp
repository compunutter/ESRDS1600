#pragma once

#include "Alerts.hpp"
#include "DirectionFinder.hpp"
#include "MapSet.hpp"
#include "Traffic.hpp"

#include <windows.h>

#include "EuroScopePlugIn.h"

#include <future>
#include <memory>
#include <string>
#include <vector>

class CExeterScreen;

// What all displays share: the maps, the traffic, the QNH and the direction finder.
class CESExeterPlugin : public EuroScopePlugIn::CPlugIn
{
public:
	CESExeterPlugin();
	virtual ~CESExeterPlugin();

	virtual EuroScopePlugIn::CRadarScreen* OnRadarScreenCreated(const char* sDisplayName, bool NeedRadarContent,
		bool GeoReferenced, bool CanBeSaved, bool CanBeCreated);
	virtual void OnNewMetarReceived(const char* sStation, const char* sFullMetar);
	virtual void OnRadarTargetPositionUpdate(EuroScopePlugIn::CRadarTarget RadarTarget);
	virtual void OnAirportRunwayActivityChanged(void);
	virtual bool OnCompileCommand(const char* sCommandLine);

	std::shared_ptr<const ESExeter::MapSet> Maps() const { return m_Maps; }
	const ESExeter::Traffic& CurrentTraffic();
	ESExeter::Status CurrentStatus() const;
	// The runways of the airfield that are set in EuroScope as in use for arrivals.
	const std::vector<std::string>& Arrivals() const { return m_Arrivals; }
	std::vector<std::string> Transmitting() const { return m_DirectionFinder.Transmitting(); }

	// The next look at the traffic gets it from EuroScope again.
	void TrafficChanged() { m_TrafficTime = 0; }

	void Forget(CExeterScreen* screen);

private:
	struct Loaded
	{
		std::shared_ptr<const ESExeter::MapSet> maps;
		bool sectorFound = false;
		std::string message;		// for the user, when there is something to say
	};

	static void CALLBACK Tick(HWND window, UINT message, UINT_PTR timer, DWORD time);
	void OnTick();
	void LookUpRunways();
	void LoadMaps(bool tell);
	void ChooseSector(const std::string& given);
	void Tell(const std::string& message);

	std::vector<CExeterScreen*> m_Screens;
	std::shared_ptr<const ESExeter::MapSet> m_Maps;
	std::future<Loaded> m_Loading;
	bool m_LoadAgain = false;		// asked for while loading
	bool m_SectorFound = false;
	int m_MetarQnh = 0;
	std::string m_MetarTime;
	ESExeter::Wind m_Wind;
	ESExeter::Weather m_Weather;
	std::vector<std::string> m_Arrivals;
	ULONGLONG m_RunwaysTime = 0;	// when they were looked up; 0 is not yet
	ESExeter::Traffic m_Traffic;
	ULONGLONG m_TrafficTime = 0;
	bool m_TrafficMoved = true;
	ESExeter::DirectionFinder m_DirectionFinder;
	UINT_PTR m_Timer = 0;
};
