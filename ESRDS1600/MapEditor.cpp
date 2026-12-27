#include "MapEditor.hpp"

#include "Paths.hpp"

#include <algorithm>

namespace ESRDS1600
{
namespace
{

const char* const WINDOW_CLASS = "ESRDS1600MapEditor";
enum Id { MapText = 100, MapList, NewButton, CopyButton, NameText, NameField, RemoveButton, FindText, FindField, TickTree, NoteText, UndoButton, CloseButton };
const UINT CLOSE_MESSAGE = WM_APP + 1;
const UINT_PTR FIND_TIMER = 1;
const UINT FIND_MS = 200;				// after the last key
const std::size_t OPENED_ITEMS = 300;	// a search that finds more leaves the groups closed
const std::size_t MOST_UNDONE = 100;
const int HIGHEST_NUMBER = 99;
const int LONGEST_NAME = 24;
const char* const HINT = "What is ticked shows on the radar at once, and is saved.";

MapEditor* s_Open = nullptr;		// there is only one

HMODULE ThisModule()
{
	HMODULE module = NULL;
	GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast<LPCSTR>(&ThisModule), &module);
	return module;
}

std::string TextOf(HWND control)
{
	std::string text(static_cast<std::size_t>(GetWindowTextLengthA(control)) + 1, '\0');
	text.resize(static_cast<std::size_t>(GetWindowTextA(control, &text[0], static_cast<int>(text.size()))));
	return text;
}

// The box of each state. Those of the tree itself know only two.
HIMAGELIST MakeBoxes(int size)
{
	const HIMAGELIST boxes = ImageList_Create(size, size, ILC_COLOR24, 4, 0);
	const HDC screen = GetDC(NULL), context = CreateCompatibleDC(screen);
	const HBITMAP bitmap = CreateCompatibleBitmap(screen, size * 4, size);
	const HGDIOBJ before = SelectObject(context, bitmap);
	const RECT all = { 0, 0, size * 4, size };
	FillRect(context, &all, GetSysColorBrush(COLOR_WINDOW));
	// The first is never shown, as a state of nought is none.
	const UINT looks[] = { DFCS_BUTTONCHECK, DFCS_BUTTONCHECK, DFCS_BUTTON3STATE | DFCS_CHECKED, DFCS_BUTTONCHECK | DFCS_CHECKED };
	for (int i = 0; i < 4; ++i)
	{
		RECT box = { i * size + 1, 1, (i + 1) * size - 1, size - 1 };
		DrawFrameControl(context, &box, DFC_BUTTON, looks[i] | DFCS_FLAT);
	}
	SelectObject(context, before);
	ImageList_Add(boxes, bitmap, NULL);
	DeleteObject(bitmap);
	DeleteDC(context);
	ReleaseDC(NULL, screen);
	return boxes;
}

UINT BoxOf(Ticked state)
{
	return INDEXTOSTATEIMAGEMASK(1 + static_cast<int>(state));
}

std::size_t CountItems(const MapChoice& choice)
{
	std::size_t count = choice.key.empty() ? 0 : 1;
	for (const MapChoice& child : choice.children)
		count += CountItems(child);
	return count;
}

} // namespace

MapEditor::~MapEditor()
{
	Close();
	// Another copy of the plugin could not use one that points into this.
	UnregisterClassA(WINDOW_CLASS, ThisModule());
}

// ---- the window -----------------------------------------------------------------------------

void MapEditor::Open(HWND owner, int number)
{
	if (m_Window == NULL)
	{
		if (m_Maps == nullptr || !Make(owner))
			return;
		m_Choices = ListChoices(*m_Maps, m_Sector.get());
		m_Open = { "/" + m_Choices.front().label };
		m_Number = 0;
	}
	Choose(number);
	const HWND above = GetWindow(m_Window, GW_OWNER);
	if (above == NULL || IsWindowVisible(above))
	{
		ShowWindow(m_Window, SW_SHOW);
		SetForegroundWindow(m_Window);
	}
	SetFocus(Control(TickTree));
}

bool MapEditor::Make(HWND owner)
{
	const INITCOMMONCONTROLSEX controls = { sizeof controls, ICC_TREEVIEW_CLASSES };
	InitCommonControlsEx(&controls);
	WNDCLASSA kind = {};
	kind.lpfnWndProc = &MapEditor::Procedure;
	kind.hInstance = ThisModule();
	kind.hCursor = LoadCursor(NULL, IDC_ARROW);
	kind.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_3DFACE + 1);
	kind.lpszClassName = WINDOW_CLASS;
	RegisterClassA(&kind);		// it may be there from the last time

	NONCLIENTMETRICSA metrics = {};
	metrics.cbSize = sizeof metrics;
	SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0);
	m_Font = CreateFontIndirectA(&metrics.lfMessageFont);
	{
		const HDC screen = GetDC(NULL);
		const HGDIOBJ before = SelectObject(screen, m_Font);
		TEXTMETRICA text;
		m_Unit = GetTextMetricsA(screen, &text) ? text.tmHeight : 15;
		SelectObject(screen, before);
		ReleaseDC(NULL, screen);
	}

	// At first on the left of the owner, away from the panel. Always on a screen that is there.
	RECT place = m_Place;
	if (IsRectEmpty(&place))
	{
		RECT beside = {};
		if (owner != NULL)
			GetWindowRect(owner, &beside);
		place = { beside.left + m_Unit * 3, beside.top + m_Unit * 7, beside.left + m_Unit * 30, beside.top + m_Unit * 48 };
	}
	MONITORINFO monitor = { sizeof monitor };
	GetMonitorInfoA(MonitorFromRect(&place, MONITOR_DEFAULTTONEAREST), &monitor);
	const RECT& work = monitor.rcWork;
	const int width = std::min(place.right - place.left, work.right - work.left), height = std::min(place.bottom - place.top, work.bottom - work.top);
	m_Window = CreateWindowExA(WS_EX_TOOLWINDOW, WINDOW_CLASS, Title().c_str(), WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN,
		std::clamp(place.left, work.left, work.right - width), std::clamp(place.top, work.top, work.bottom - height), width, height,
		owner, NULL, ThisModule(), this);
	if (m_Window == NULL)
	{
		Gone();
		return false;
	}

	const auto make = [&](const char* type, const char* text, DWORD style, int id, DWORD extra = 0)
	{
		const HWND control = CreateWindowExA(extra, type, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, m_Window,
			reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), ThisModule(), NULL);
		SendMessageA(control, WM_SETFONT, reinterpret_cast<WPARAM>(m_Font), FALSE);
		return control;
	};
	make("STATIC", "&Map", SS_LEFT, MapText);
	make("COMBOBOX", "", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, MapList);
	make("BUTTON", "Ne&w", WS_TABSTOP, NewButton);
	make("BUTTON", "&Copy", WS_TABSTOP, CopyButton);
	make("STATIC", "&Name", SS_LEFT, NameText);
	SendMessageA(make("EDIT", "", WS_TABSTOP | ES_AUTOHSCROLL | ES_UPPERCASE, NameField, WS_EX_CLIENTEDGE), EM_SETLIMITTEXT, LONGEST_NAME, 0);
	make("BUTTON", "", WS_TABSTOP, RemoveButton);
	make("STATIC", "&Find", SS_LEFT, FindText);
	make("EDIT", "", WS_TABSTOP | ES_AUTOHSCROLL, FindField, WS_EX_CLIENTEDGE);
	const HWND tree = make(WC_TREEVIEWA, "", WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS, TickTree, WS_EX_CLIENTEDGE);
	make("STATIC", HINT, SS_LEFT | SS_NOPREFIX, NoteText);
	make("BUTTON", "&Undo", WS_TABSTOP | WS_DISABLED, UndoButton);
	make("BUTTON", "Close", WS_TABSTOP, CloseButton);
	m_Boxes = MakeBoxes(m_Unit + 1);
	TreeView_SetImageList(tree, m_Boxes, TVSIL_STATE);
	Lay();

	// EuroScope looks at every key before its windows do and sends letters to its command line.
	// The hook comes before that, and only takes what is meant for this window.
	s_Open = this;
	m_Hook = SetWindowsHookExA(WH_GETMESSAGE, &MapEditor::KeyHook, NULL, GetCurrentThreadId());
	return true;
}

void MapEditor::Close()
{
	if (m_Window == NULL)
		return;
	TakeName();
	GetWindowRect(m_Window, &m_Place);
	const HWND owner = GetWindow(m_Window, GW_OWNER);
	const bool active = GetForegroundWindow() == m_Window;
	DestroyWindow(m_Window);
	if (active && owner != NULL)
		SetForegroundWindow(owner);
}

// The window is no longer there. Its owner may have taken it along.
void MapEditor::Gone()
{
	if (m_Hook != NULL)
		UnhookWindowsHookEx(m_Hook);
	if (m_Boxes != NULL)
		ImageList_Destroy(m_Boxes);
	if (m_Font != NULL)
		DeleteObject(m_Font);
	m_Hook = NULL;
	m_Boxes = NULL;
	m_Font = NULL;
	m_Window = m_Focus = NULL;
	if (s_Open == this)
		s_Open = nullptr;
	m_Choices.clear();
	m_Listed.clear();
	m_Rows.clear();
	m_Names.clear();
	m_Before.clear();
	m_Words.clear();
}

void MapEditor::Lay()
{
	RECT area;
	GetClientRect(m_Window, &area);
	const int u = m_Unit, gap = u / 2, line = u + 9, button = u * 9 / 2, label = u * 3;
	const int right = area.right - gap, field = gap + label;
	const auto place = [&](int id, int left, int top, int end, int bottom)
	{
		MoveWindow(Control(id), left, top, std::max(1, end - left), std::max(1, bottom - top), TRUE);
	};
	int y = gap;
	place(MapText, gap, y + 4, field, y + line);
	place(MapList, field, y, right - 2 * (button + gap), y + line + u * 20);		// with the list that drops down
	place(NewButton, right - 2 * button - gap, y, right - button - gap, y + line);
	place(CopyButton, right - button, y, right, y + line);
	y += line + gap;
	place(NameText, gap, y + 4, field, y + line);
	place(NameField, field, y, right - 2 * (button + gap), y + line);
	place(RemoveButton, right - 2 * button - gap, y, right, y + line);
	y += line + gap;
	place(FindText, gap, y + 4, field, y + line);
	place(FindField, field, y, right, y + line);
	y += line + gap;
	const int foot = area.bottom - gap - line, note = foot - gap - 2 * u;
	place(TickTree, gap, y, right, note - gap);
	place(NoteText, gap, note, right, note + 2 * u);
	place(UndoButton, gap, foot, gap + button, foot + line);
	place(CloseButton, right - button, foot, right, foot + line);
}

LRESULT CALLBACK MapEditor::Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_NCCREATE)
	{
		MapEditor* const self = static_cast<MapEditor*>(reinterpret_cast<CREATESTRUCTA*>(lParam)->lpCreateParams);
		SetWindowLongPtrA(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
		self->m_Window = window;
	}
	MapEditor* const self = reinterpret_cast<MapEditor*>(GetWindowLongPtrA(window, GWLP_USERDATA));
	if (self == nullptr)
		return DefWindowProcA(window, message, wParam, lParam);
	if (message == WM_NCDESTROY)
	{
		SetWindowLongPtrA(window, GWLP_USERDATA, 0);
		self->Gone();
		return DefWindowProcA(window, message, wParam, lParam);
	}
	return self->Handle(message, wParam, lParam);
}

LRESULT CALLBACK MapEditor::KeyHook(int code, WPARAM wParam, LPARAM lParam)
{
	MSG* const message = reinterpret_cast<MSG*>(lParam);
	if (code == HC_ACTION && wParam == PM_REMOVE && s_Open != nullptr && message->message >= WM_KEYFIRST && message->message <= WM_KEYLAST
		&& message->hwnd != NULL && (message->hwnd == s_Open->m_Window || IsChild(s_Open->m_Window, message->hwnd)))
	{
		MSG key = *message;
		message->message = WM_NULL;
		message->wParam = 0;
		message->lParam = 0;
		if (!IsDialogMessageA(s_Open->m_Window, &key))
		{
			TranslateMessage(&key);
			DispatchMessageA(&key);
		}
		return 0;
	}
	return CallNextHookEx(NULL, code, wParam, lParam);
}

LRESULT MapEditor::Handle(UINT message, WPARAM wParam, LPARAM lParam)
{
	const HWND window = m_Window;
	switch (message)
	{
	case WM_SIZE:
		if (Control(CloseButton) != NULL)
			Lay();
		return 0;
	case WM_GETMINMAXINFO:
		reinterpret_cast<MINMAXINFO*>(lParam)->ptMinTrackSize = { m_Unit * 22, m_Unit * 20 };
		return 0;
	case WM_ACTIVATE:
		// Windows gives the keyboard back to a dialog, but not to a window like this.
		if (LOWORD(wParam) == WA_INACTIVE && IsChild(window, GetFocus()))
			m_Focus = GetFocus();
		break;
	case WM_SETFOCUS:
		SetFocus(m_Focus != NULL ? m_Focus : Control(TickTree));
		return 0;
	case WM_COMMAND:
		Command(LOWORD(wParam), HIWORD(wParam));
		return 0;
	case WM_NOTIFY:
		return Notify(*reinterpret_cast<const NMHDR*>(lParam));
	case WM_TIMER:
		if (wParam == FIND_TIMER)
		{
			KillTimer(window, FIND_TIMER);
			m_Words = Trim(TextOf(Control(FindField)));
			Tell(HINT);
			ShowTree();
		}
		return 0;
	case WM_CLOSE:
		// It may have come from a key, and the hook for those goes with the window.
		PostMessageA(window, CLOSE_MESSAGE, 0, 0);
		return 0;
	case CLOSE_MESSAGE:
		Close();
		return 0;
	}
	return DefWindowProcA(window, message, wParam, lParam);
}

void MapEditor::Command(int control, int what)
{
	switch (control)
	{
	case IDOK:
		if (GetFocus() == Control(NameField))
			TakeName();
		break;
	case IDCANCEL:
	case CloseButton:
		SendMessageA(m_Window, WM_CLOSE, 0, 0);
		break;
	case MapList:
		if (what == CBN_SELCHANGE)
		{
			const LRESULT chosen = SendMessageA(Control(MapList), CB_GETCURSEL, 0, 0);
			if (chosen >= 0 && static_cast<std::size_t>(chosen) < m_Maps->plans.size())
			{
				Choose(m_Maps->plans[chosen].number);
				m_Host.show(m_Number);
			}
		}
		break;
	case NameField:
		if (what == EN_KILLFOCUS)
			TakeName();
		break;
	case FindField:
		if (what == EN_CHANGE)
			SetTimer(m_Window, FIND_TIMER, FIND_MS, NULL);
		break;
	case NewButton: AddMap(false); break;
	case CopyButton: AddMap(true); break;
	case RemoveButton: RemoveMap(); break;
	case UndoButton: Undo(); break;
	}
}

LRESULT MapEditor::Notify(const NMHDR& header)
{
	if (header.idFrom != TickTree)
		return 0;
	switch (header.code)
	{
	case NM_CLICK:
	case NM_DBLCLK:
	{
		// The second of two quick clicks comes as a double click. On a box it is one like the first.
		const DWORD at = GetMessagePos();
		TVHITTESTINFO hit = {};
		hit.pt = { static_cast<short>(LOWORD(at)), static_cast<short>(HIWORD(at)) };
		ScreenToClient(header.hwndFrom, &hit.pt);
		const HTREEITEM item = TreeView_HitTest(header.hwndFrom, &hit);
		if (item == NULL || (hit.flags & TVHT_ONITEMSTATEICON) == 0)
			return 0;
		TreeView_SelectItem(header.hwndFrom, item);
		TVITEMA found = {};
		found.mask = TVIF_PARAM;
		found.hItem = item;
		SendMessageA(header.hwndFrom, TVM_GETITEMA, 0, reinterpret_cast<LPARAM>(&found));
		Tick(static_cast<std::size_t>(found.lParam));
		return 1;
	}
	case TVN_KEYDOWN:
	{
		const HTREEITEM item = TreeView_GetSelection(header.hwndFrom);
		if (reinterpret_cast<const NMTVKEYDOWN&>(header).wVKey != VK_SPACE || item == NULL)
			return 0;
		TVITEMA found = {};
		found.mask = TVIF_PARAM;
		found.hItem = item;
		SendMessageA(header.hwndFrom, TVM_GETITEMA, 0, reinterpret_cast<LPARAM>(&found));
		Tick(static_cast<std::size_t>(found.lParam));
		return 1;
	}
	case TVN_ITEMEXPANDINGA:
	case TVN_ITEMEXPANDINGW:
	{
		const NMTREEVIEWA& change = reinterpret_cast<const NMTREEVIEWA&>(header);
		const std::size_t row = static_cast<std::size_t>(change.itemNew.lParam);
		if (row < m_Rows.size() && !m_Rows[row].filled)
		{
			Fill(row);
			ShowTicks();
		}
		return 0;
	}
	case TVN_ITEMEXPANDEDA:
	case TVN_ITEMEXPANDEDW:
	{
		const NMTREEVIEWA& change = reinterpret_cast<const NMTREEVIEWA&>(header);
		const std::size_t row = static_cast<std::size_t>(change.itemNew.lParam);
		if (m_Words.empty() && row < m_Rows.size() && change.action == TVE_EXPAND)
			m_Open.insert(m_Rows[row].path);
		else if (m_Words.empty() && row < m_Rows.size() && change.action == TVE_COLLAPSE)
			m_Open.erase(m_Rows[row].path);
		return 0;
	}
	}
	return 0;
}

// ---- what it shows --------------------------------------------------------------------------

void MapEditor::SetMaps(std::shared_ptr<const MapSet> maps, std::shared_ptr<const SectorData> sector, const std::vector<MapPlan>& originals)
{
	m_Maps = std::move(maps);
	m_Sector = std::move(sector);
	m_Originals = originals;
	if (m_Window == NULL || m_Asking)
		return;
	SetWindowTextA(m_Window, Title().c_str());
	m_Before.clear();
	m_Choices = ListChoices(*m_Maps, m_Sector.get());
	const int number = m_Number;
	m_Number = 0;
	Choose(number);
}

std::string MapEditor::Title() const
{
	return (m_Maps == nullptr ? std::string() : m_Maps->title + " ") + "Radar - Edit Maps";
}

void MapEditor::Tell(const std::string& text)
{
	if (m_Window != NULL)
		SetWindowTextA(Control(NoteText), text.c_str());
}

void MapEditor::Follow(int number)
{
	if (m_Window == NULL || number == m_Number || FindPlan(m_Maps->plans, number) == nullptr)
		return;
	TakeName();
	Choose(number);
}

// The first map when there is none of this number.
void MapEditor::Choose(int number)
{
	if (m_Maps->plans.empty())
		return;
	const MapPlan* const plan = FindPlan(m_Maps->plans, number);
	const bool fresh = m_Number == 0;
	m_Map = plan == nullptr ? 0 : plan - m_Maps->plans.data();
	m_Number = Plan().number;
	ShowMap();
	if (fresh || m_Missing || !ListMissing(*m_Maps, m_Map).children.empty())
		ShowTree();
	else
		ShowTicks();
}

void MapEditor::ShowMap()
{
	std::vector<std::string> names;
	for (const MapPlan& plan : m_Maps->plans)
	{
		const MapPlan* const original = FindPlan(m_Originals, plan.number);
		names.push_back(std::to_string(plan.number) + "   " + plan.name + (original != nullptr && *original != plan ? "   (changed)" : ""));
	}
	const HWND list = Control(MapList);
	if (names != m_Names)
	{
		SendMessageA(list, CB_RESETCONTENT, 0, 0);
		for (const std::string& name : names)
			SendMessageA(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
		m_Names = std::move(names);
	}
	SendMessageA(list, CB_SETCURSEL, m_Map, 0);
	if (TextOf(Control(NameField)) != Plan().name)
		SetWindowTextA(Control(NameField), Plan().name.c_str());
	const MapPlan* const original = FindPlan(m_Originals, m_Number);
	const char* const remove = original == nullptr ? "&Delete map" : "&Restore original";
	if (TextOf(Control(RemoveButton)) != remove)
		SetWindowTextA(Control(RemoveButton), remove);
	// A button that has the keyboard would keep it from everything else once it is grey.
	const auto enable = [&](int id, bool on)
	{
		if (!on && GetFocus() == Control(id))
			SetFocus(Control(TickTree));
		EnableWindow(Control(id), on);
	};
	enable(RemoveButton, original == nullptr || *original != Plan());
	enable(UndoButton, !m_Before.empty());
}

// Without ticks, which ShowTicks gives them.
void MapEditor::Add(const std::vector<MapChoice>& choices, HTREEITEM parent, const std::string& path)
{
	HTREEITEM last = TVI_FIRST;
	for (const MapChoice& choice : choices)
	{
		const bool group = !choice.children.empty();
		std::string label = choice.label;
		if (group)
			label += "  (" + std::to_string(CountItems(choice)) + ")";
		TVINSERTSTRUCTA made = {};
		made.hParent = parent;
		made.hInsertAfter = last;
		made.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_STATE | TVIF_CHILDREN;
		made.item.pszText = &label[0];
		made.item.lParam = static_cast<LPARAM>(m_Rows.size());
		made.item.state = BoxOf(Ticked::No);
		made.item.stateMask = TVIS_STATEIMAGEMASK;
		made.item.cChildren = group ? 1 : 0;
		last = reinterpret_cast<HTREEITEM>(SendMessageA(Control(TickTree), TVM_INSERTITEMA, 0, reinterpret_cast<LPARAM>(&made)));
		m_Rows.push_back({ &choice, last, Ticked::No, group ? path + "/" + choice.label : std::string(), !group });
	}
}

// There are thousands of things, and most groups are never opened. They get their rows when they are.
void MapEditor::Fill(std::size_t row)
{
	if (row >= m_Rows.size() || m_Rows[row].filled)
		return;
	m_Rows[row].filled = true;
	const std::string path = m_Rows[row].path;
	Add(m_Rows[row].choice->children, m_Rows[row].item, path);
}

void MapEditor::ShowTree()
{
	const HWND tree = Control(TickTree);
	SendMessageA(tree, WM_SETREDRAW, FALSE, 0);
	m_Rows.clear();
	TreeView_DeleteAllItems(tree);
	m_Listed = FindChoices(m_Choices, m_Words);
	MapChoice missing = ListMissing(*m_Maps, m_Map);
	m_Missing = !missing.children.empty();
	if (m_Missing && m_Words.empty())
		m_Listed.push_back(std::move(missing));
	Add(m_Listed, TVI_ROOT, std::string());
	std::size_t items = 0;
	for (const MapChoice& choice : m_Listed)
		items += CountItems(choice);
	const bool open = !m_Words.empty() && items <= OPENED_ITEMS;
	// Those that are opened add rows, which are looked at as well.
	for (std::size_t row = 0; row < m_Rows.size(); ++row)
		if (!m_Rows[row].path.empty() && (open || (m_Words.empty() && m_Open.count(m_Rows[row].path) != 0)))
		{
			Fill(row);
			TreeView_Expand(tree, m_Rows[row].item, TVE_EXPAND);
		}
	if (!m_Rows.empty())
		TreeView_SelectSetFirstVisible(tree, m_Rows.front().item);
	ShowTicks();
	SendMessageA(tree, WM_SETREDRAW, TRUE, 0);
	InvalidateRect(tree, NULL, TRUE);
	if (m_Rows.empty())
		Tell("Nothing here has \"" + m_Words + "\" in its name.");
}

void MapEditor::ShowTicks()
{
	const MapKeys shown = KeysOn(*m_Maps, m_Map);
	for (Row& row : m_Rows)
	{
		const Ticked state = StateOf(*row.choice, shown, Plan());
		if (state == row.state)
			continue;
		row.state = state;
		TVITEMA item = {};
		item.mask = TVIF_STATE;
		item.hItem = row.item;
		item.state = BoxOf(state);
		item.stateMask = TVIS_STATEIMAGEMASK;
		SendMessageA(Control(TickTree), TVM_SETITEMA, 0, reinterpret_cast<LPARAM>(&item));
	}
}

// ---- what is done with it -------------------------------------------------------------------

void MapEditor::Tick(std::size_t row)
{
	if (row >= m_Rows.size() || !HasMap())
		return;
	std::vector<MapPlan> plans = m_Maps->plans;
	plans[m_Map] = Change(*m_Maps, m_Map, FindPlan(m_Originals, m_Number), *m_Rows[row].choice, m_Rows[row].state != Ticked::Yes);
	Apply(plans, m_Number);
}

void MapEditor::Apply(const std::vector<MapPlan>& plans, int number)
{
	if (plans == m_Maps->plans)
		return;
	m_Before.push_back({ m_Maps->plans, m_Number });
	if (m_Before.size() > MOST_UNDONE)
		m_Before.erase(m_Before.begin());
	Send(plans, number);
}

void MapEditor::Send(const std::vector<MapPlan>& plans, int number)
{
	Tell(HINT);
	m_Asking = true;
	m_Host.change(plans);
	m_Asking = false;
	Choose(number);
	m_Host.show(m_Number);
}

void MapEditor::Undo()
{
	if (m_Before.empty())
		return;
	const Before before = std::move(m_Before.back());
	m_Before.pop_back();
	Send(before.plans, before.number);
}

// A colon would end the name in the file.
void MapEditor::TakeName()
{
	if (!HasMap())
		return;
	std::string name = TextOf(Control(NameField));
	name.erase(std::remove(name.begin(), name.end(), ':'), name.end());
	name = Trim(name);
	std::vector<MapPlan> plans = m_Maps->plans;
	if (!name.empty())
		plans[m_Map].name = name;
	if (plans == m_Maps->plans)
		ShowMap();
	else
		Apply(plans, m_Number);
}

void MapEditor::AddMap(bool copy)
{
	std::vector<MapPlan> plans = m_Maps->plans;
	int number = 1;
	while (FindPlan(plans, number) != nullptr)
		++number;
	if (number > HIGHEST_NUMBER)
		return Tell("There is no number left for another map.");
	MapPlan plan;
	if (copy && HasMap())
		plan = Plan();
	plan.number = number;
	plan.name = "MAP " + std::to_string(number);
	plans.push_back(plan);
	Apply(plans, number);
	SetFocus(Control(NameField));
	SendMessageA(Control(NameField), EM_SETSEL, 0, -1);
}

// A map that came with the plugin goes back to what it was.
void MapEditor::RemoveMap()
{
	if (!HasMap())
		return;
	std::vector<MapPlan> plans = m_Maps->plans;
	const MapPlan* const original = FindPlan(m_Originals, m_Number);
	int next = m_Number;
	if (original != nullptr)
		plans[m_Map] = *original;
	else
	{
		plans.erase(plans.begin() + m_Map);
		next = plans.empty() ? 0 : plans[m_Map == 0 ? 0 : m_Map - 1].number;
	}
	Apply(plans, next);
}

} // namespace ESRDS1600
