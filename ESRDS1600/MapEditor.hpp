#pragma once

#include "MapEdit.hpp"

#include <windows.h>
#include <commctrl.h>

#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace ESRDS1600
{

// The window in which the user ticks what each map shows, much as in the display settings of
// EuroScope. An ordinary window of Windows, as there is a lot to scroll and search through.
// It knows nothing of EuroScope.
class MapEditor
{
public:
	// What it asks of the plugin.
	struct Host
	{
		// These are the maps from now on. It is given them with SetMaps before this is over.
		std::function<void(const std::vector<MapPlan>&)> change;
		std::function<void(int)> show;		// this map on the radar
	};

	explicit MapEditor(Host host) : m_Host(std::move(host)) {}
	~MapEditor();
	MapEditor(const MapEditor&) = delete;
	MapEditor& operator=(const MapEditor&) = delete;

	void Open(HWND owner, int number);
	void Close();
	bool IsOpen() const { return m_Window != NULL; }

	// Maps that the window did not ask for are a new start, with nothing to undo.
	void SetMaps(std::shared_ptr<const MapSet> maps, std::shared_ptr<const SectorData> sector, const std::vector<MapPlan>& originals);
	// The radar shows this map now.
	void Follow(int number);
	void Tell(const std::string& text);

private:
	struct Row
	{
		const MapChoice* choice;
		HTREEITEM item;
		Ticked state;
		std::string path;		// of a group, with those that it is in
		bool filled;			// what is in the group has rows as well
	};

	struct Before
	{
		std::vector<MapPlan> plans;
		int number;
	};

	static LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
	static LRESULT CALLBACK KeyHook(int code, WPARAM wParam, LPARAM lParam);
	LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);
	bool Make(HWND owner);
	void Gone();
	void Lay();
	void Command(int control, int what);
	LRESULT Notify(const NMHDR& header);

	bool HasMap() const { return m_Maps != nullptr && m_Map < m_Maps->plans.size(); }
	const MapPlan& Plan() const { return m_Maps->plans[m_Map]; }
	std::string Title() const;
	void Choose(int number);
	void ShowMap();
	void ShowTree();
	void Add(const std::vector<MapChoice>& choices, HTREEITEM parent, const std::string& path);
	void Fill(std::size_t row);
	void ShowTicks();
	void Tick(std::size_t row);
	void Apply(const std::vector<MapPlan>& plans, int number);
	void Send(const std::vector<MapPlan>& plans, int number);
	void Undo();
	void TakeName();
	void AddMap(bool copy);
	void RemoveMap();
	HWND Control(int id) const { return GetDlgItem(m_Window, id); }

	Host m_Host;
	std::shared_ptr<const MapSet> m_Maps;
	std::shared_ptr<const SectorData> m_Sector;
	std::vector<MapPlan> m_Originals;
	std::vector<MapChoice> m_Choices;		// all there are
	std::vector<MapChoice> m_Listed;		// those in the tree
	std::vector<Row> m_Rows;
	std::set<std::string> m_Open;			// paths of the groups that are open while nothing is searched for
	std::string m_Words;					// that are searched for
	std::vector<Before> m_Before;			// to undo, the last one last
	std::vector<std::string> m_Names;		// in the list of maps
	std::size_t m_Map = 0;					// its place in the plans
	int m_Number = 0;
	bool m_Asking = false;					// the plugin is at work on a change of this window
	bool m_Missing = false;					// the tree has things that were not found

	HWND m_Window = NULL;
	HWND m_Focus = NULL;					// what had the keyboard when another window took it
	HFONT m_Font = NULL;
	HIMAGELIST m_Boxes = NULL;
	HHOOK m_Hook = NULL;
	RECT m_Place = {};						// where it was closed
	int m_Unit = 15;						// height of the text
};

} // namespace ESRDS1600
