#include "Plugin.hpp"

static CESRDS1600Plugin* g_Plugin = NULL;

void __declspec(dllexport) EuroScopePlugInInit(EuroScopePlugIn::CPlugIn** ppPlugInInstance)
{
	g_Plugin = new CESRDS1600Plugin();
	*ppPlugInInstance = g_Plugin;
}

void __declspec(dllexport) EuroScopePlugInExit(void)
{
	delete g_Plugin;
	g_Plugin = NULL;
}
