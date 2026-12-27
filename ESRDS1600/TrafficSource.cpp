#include "TrafficSource.hpp"

#include "Geo.hpp"

namespace ESRDS1600
{
namespace
{

const double REACH_NM = 200.0;
const int HISTORY = 12;				// a minute, for trails of 50 seconds and the paint behind the plot
const int SLOWEST = 40;				// knots; the moving target filter takes out what is slower

std::string Text(const char* text)
{
	return text == NULL ? std::string() : std::string(text);
}

GeoPoint PlaceOf(const EuroScopePlugIn::CRadarTargetPositionData& position)
{
	const EuroScopePlugIn::CPosition place = position.GetPosition();
	return { place.m_Latitude, place.m_Longitude };
}

} // namespace

Traffic CollectTraffic(EuroScopePlugIn::CPlugIn& plugin, const GeoPoint& centre)
{
	Traffic traffic;
	for (EuroScopePlugIn::CRadarTarget radar = plugin.RadarTargetSelectFirst(); radar.IsValid();
		radar = plugin.RadarTargetSelectNext(radar))
	{
		EuroScopePlugIn::CRadarTargetPositionData position = radar.GetPosition();
		if (!position.IsValid() || position.GetReportedGS() < SLOWEST)
			continue;
		Target target;
		target.position = PlaceOf(position);
		if (DistanceNm(centre, target.position) > REACH_NM)
			continue;

		const int seen = position.GetRadarFlags();
		target.callsign = Text(radar.GetCallsign());
		target.squawk = Text(position.GetSquawk());
		target.flightLevel = position.GetFlightLevel();
		target.verticalSpeed = radar.GetVerticalSpeed();
		target.groundSpeed = position.GetReportedGS();
		target.track = radar.GetTrackHeading();
		target.modeC = position.GetTransponderC();
		target.ident = position.GetTransponderI();
		target.primary = (seen & EuroScopePlugIn::RADAR_POSITION_PRIMARY) != 0;
		target.secondary = (seen & (EuroScopePlugIn::RADAR_POSITION_SECONDARY_C | EuroScopePlugIn::RADAR_POSITION_SECONDARY_S)) != 0;

		for (int i = 0; i < HISTORY; ++i)
		{
			position = radar.GetPreviousPosition(position);
			if (!position.IsValid())
				break;
			target.history.push_back(PlaceOf(position));
		}

		const EuroScopePlugIn::CFlightPlan plan = radar.GetCorrelatedFlightPlan();
		if (plan.IsValid())
		{
			target.correlated = true;
			target.mine = plan.GetTrackingControllerIsMe();
			target.offered = plan.GetState() == EuroScopePlugIn::FLIGHT_PLAN_STATE_TRANSFER_TO_ME_INITIATED;
			target.type = Text(plan.GetFlightPlanData().GetAircraftFPType());
			target.destination = Text(plan.GetFlightPlanData().GetDestination());
			// 1 and 2 stand for a cleared approach.
			const int cleared = plan.GetClearedAltitude();
			target.clearedLevel = cleared > 2 ? cleared : 0;
		}
		traffic.push_back(std::move(target));
	}
	return traffic;
}

} // namespace ESRDS1600
