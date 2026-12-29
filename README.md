# ESRDS1600

EuroScope plugin that recreates the RDS1600 radar display of Exeter ATC and of other airports.

It was called ESExeter up to version 0.3.0. See [below](#coming-from-esexeter) for how to change over.

![The display with example traffic](docs/display.png)

## Airports

| | Exeter | Yeovilton | Southend | Teesside | Any other |
|---|---|---|---|---|---|
| Code | EGTE | EGDY | EGMC | EGNV | |
| Made after | Photographs of 2019 and 2022, see [below](#the-real-display) | One photograph, May 2024, and the colours of Brize Norton | One photograph from the side, December 2019 | One small photograph | None |
| Panel | Left | Box at the bottom right, Mode S page at the top left | As Yeovilton | Right | Left |

![Yeovilton with the menu open](docs/yeovilton.png)

![Southend](docs/southend.png)

![Teesside](docs/teesside.png)

An airport without a file of its own gets a plain display from what the sector file has: coast, airspace, danger areas, aerodrome zones, centrelines and bases. It is not like any real one.

### Choosing the airport

A view of the type **Exeter Radar** is for Exeter, as it always was. One of the type **RDS1600 Radar** is for the airport in the file name of the profile, by its code or its name, as in `EGDY_RDS1600.prf` or `Southend.prf`, and for Exeter when there is none.

**ENG > AIRPORT** changes it, and so does `.rds airport EGDY`, which knows every airport that has a runway in the sector file. The display then starts again with what is usual at that airport. Font, text sizes, cursor and the like stay. The view is saved with its airport, so there can be a view for each, also in the same profile and at the same time.

### Where everything is kept

| What | Where |
|---|---|
| The airport, and everything that is set on the panel and in the settings window | The view, `.asr`. Save it after changing them |
| Colours, layers, maps, radar head, codes, transition altitude and first settings of an airport | A map file for each. Those of the four airports are built into the plugin. A copy beside the DLL is used instead |
| What was changed with the map editor, and the QFE that was set on the pressure display | A file for each airport beside the DLL, for all profiles |

| Airport | Map file | Changes |
|---|---|---|
| Exeter | `ESRDS1600_Maps.txt` | `ESRDS1600_MyMaps.txt` |
| Yeovilton | `ESRDS1600_EGDY.txt` | `ESRDS1600_EGDY_MyMaps.txt` |
| Others | The same with their code | The same with their code |

The map files of the four airports and the blank one are also with each [release](https://github.com/compunutter/ESRDS1600/releases), as examples. The plugin does not need them. While one is beside the DLL it is used instead of the one that is built in, and does not change when the plugin is updated.

To make a display for another airport, copy [ESRDS1600_Blank.txt](ESRDS1600/ESRDS1600_Blank.txt) beside the DLL as `ESRDS1600_EGHH.txt`, with its own code, and change what is different. `{ICAO}` in the file stands for that code. The airport is then under **ENG > AIRPORT**.

### What is a guess at the other airports

The panel, the menu and what the buttons do are those of Exeter, because they are the same system. The airspace is from the sector file and is that of today.

| Airport | Known from the photograph | Not known, or a guess |
|---|---|---|
| Yeovilton | The box, the Mode S page, rings with numbers, codes in place of callsigns, map 1. Places that are not in the sector file are right to about 0.2 nm. The minimum altitudes are not from the photograph but from a newer chart, [below](#minimum-altitudes-at-yeovilton). The colours are measured in two pictures of the RDS1600 at Brize Norton that were taken from the computer itself, as the photograph is paler than the screen | The names of the two radars, which are blurred. What the white line around the area is, and two of the marks. Whether the real display has the minimum altitudes of the newer chart by now. The colours of the Mode S page, the coast and the aircraft, which are not in the pictures of Brize Norton. Maps 2 to 4 |
| Southend | Colours, the box, the Mode S page, `Southend Selex`. The transition level in it fits a transition altitude of 6000 feet. Places that are not in the sector file are right to about 1 nm | What the green line in the west and the coloured areas on map 3 are. The primary radar is off in the photograph and on here. All map names |
| Teesside | Colours, the panel on the right, the inset with the final for 23, the map name, which can almost be read | The size of the filled finals, the transition altitude of 6000 feet, and all other maps |

The codes that each gives out, for the warning of two aircraft with the same one, are those of its positions in the UK sector file.

### Minimum altitudes at Yeovilton

![Yeovilton with all minimum altitudes](docs/yeovilton_altitudes.png)

They are those of the ATC Surveillance Minimum Altitude chart in the UK Mil AIP (AD 2 - EGDY - 1 - 25, 20 FEB 25), which came with [issue 2](https://github.com/compunutter/ESRDS1600/issues/2). The lines and the places of the heights are read from the drawing in the file, and not measured in a picture. The heights are the ones in bold type, which are above the QNH. The approach areas (FAVA) and their heights are left out.

The photograph of May 2024 has 2000 where the chart has 3000, and does not show the whole 15 nm circle. The part that it does not show is **Minimum altitudes, rest of the 15 nm circle** in the [map editor](#changing-the-maps). The minimum altitudes do not follow the AIRAC cycle, so check them when there is a newer chart.

## The real display

This is about Exeter. It is almost certainly an **RDS1600**, made by Flight Refuelling Ltd, later Cobham and now Chelton. The successor is called RDSControl. The photographs of Exeter match the [picture of an RDS1600](https://www.pelig.hr/cobham/?&SingleProduct=273) panel for panel: the inset map, the status lines in two columns, the row of five flags, the three functions of the mouse buttons and the menu of four by four. No document was found that names the system Exeter uses, so this rests on the pictures.

What is known, and from where:

| Part | Source |
|---|---|
| Panel, colours, symbols, map 4 and its name, message 28 | Photographs of the display, 2019 |
| Text without smoothing, plots with a filled middle where there is a primary return, blue cursor | Photographs, 2019 |
| The sixteen buttons of the main menu and their places, panel of three equal squares, prompt `Select function` | Picture of an RDS1600 of 2001 at full size, and photographs of Exeter, June 2022, where the same buttons can be made out |
| Transition level and time beside the QNH, as `TL040 18:31` | Photographs, June 2022, and pictures of the same system elsewhere |
| Bold northern boundary, Dartmoor filled in red, on one photograph without its western part | Photographs, June 2022. The boundary has the same corners in 2019, but dashed |
| Tall layout | Photograph of the approach room, about 2008 |
| Labels: `A30` below the transition altitude, `044` above, arrow or dash | The same, and pictures in Airprox reports [2015001](https://www.airproxboard.org.uk/uploadedFiles/Content/Standard_content/Airprox_report_files/2015/Airprox%20Report%202015001.pdf) and [2016061](https://www.airproxboard.org.uk/uploadedFiles/Content/Standard_content/Airprox_report_files/2016/Airprox%20Report%202016061.pdf) |
| Range and bearing measured from the radar head, magnetic | The readout in the photograph fits that, and not the middle of the airfield |
| Transition altitude and levels | Exeter vMATS |
| Airspace lines east of Exeter on map 4 | Wide photograph, 2019. Drawn as that airspace is today, so not every line is the same. A second long line south of the first has no counterpart now, and the fixes ADSOM, BEWLI, MULIT and ATWEL are no longer in the sector file |
| Coast, airspace, danger areas, fixes, runway, radar head | UK sector file |
| Filter page | Picture of an RDS1600 of 2001, which is not of Exeter: its place, rows, columns and colours, and that filter 1 is `AAAA IN ON` and the others `0000 IN OFF` |
| Wind display | Photograph of the radar room, June 2022, and the manual of the [Vaisala WID511](https://docs.vaisala.com/r/M211109EN-L/en-US/GUID-1E284424-28CE-4698-8777-0038B726583E/GUID-F2804EFD-EDD6-4F8A-B58A-51D4A571171A/GUID-43BF1FEF-2DD0-4416-8F55-F462E5381B08), which looks the same |
| RVR display | The same photograph, the [manual](https://s.campbellsci.com/documents/eu/manuals/irvr%20-%201101.pdf) of the Campbell Scientific IRVR controller, and Campbell's [case study of Exeter](https://s.campbellsci.com/documents/eu/case-studies/exeter_airport_irvr.pdf), which has the line for the weather |
| Temperature and pressure display | The same photograph for the layout, and the manual of the [Vaisala WID513](https://docs.vaisala.com/r/M211676EN-G/en-US/GUID-1E284424-28CE-4698-8777-0038B726583E/GUID-166D34EF-648A-49C9-B620-F4FEE348A98C) for what such a display can show and how it writes it |
| QFE 3 hPa below the QNH | Exeter vMATS |

What is **a guess**, because no photograph or document shows it:

- What the sixteen buttons of the main menu do. Their names are real, but every page behind them is made up, other than the keypad.
- That Dartmoor is filled while its danger areas are active, and that the controller sets that.
- That the time beside the QNH is when it was entered. For one from the METAR it is the time of the METAR here.
- The names and contents of all maps but number 4.
- That the RNP fixes go with the runway in use. The photograph has only those of runway 08, under a map name without a runway, and the wind that morning was 080 at 15 knots.
- That the inset can have another map. In the photograph it has the same one.
- `Trails: OFF/25s` as secondary and primary trails.
- `U` beside a plot as *above the upper level*, and `O'RIDE` as what overrides that.
- What the code filters do, which is worked out from their page alone: `A` as any digit, `IN` as showing only those codes, and `OUT` as hiding them. So is what stays visible: the primary return, and the aircraft that are never hidden. That **FILTER SELECT** is lit while codes are hidden is made up.
- `VF` on the filter page as volume filters. Those in the picture have the names `B4 ETC` and `R77 ETC`. The ones of Exeter are not known, so all eight are empty here and do nothing.
- `CCS` as callsigns in place of codes, and `U/C` as codes all the same.
- The numbers of all messages but 28.
- That the wind display is a WID511. It is about 60 pixels wide in the photograph, which is enough for its layout and colours, but not for its small print. Its night colours are not in the manual.
- What the values on the pressure display are, and its title. The photograph shows two columns of three, the upper two on the right with a decimal, but it is too small to read. Temperature, dewpoint, humidity, QNH, QFE and transition level fit that and are what such a display has.

## Installing

1. Build it, or take `bin\Win32\Release\ESRDS1600.dll`.
2. In EuroScope, load it under **Other SET > Plug-ins**.
3. Make a new view (`.asr`) and choose the display type **Exeter Radar**, which opens on Exeter at 40 miles, or **RDS1600 Radar** for [another airport](#choosing-the-airport).
4. Save the view. The settings of the panel and of the settings window are saved in it, so save it again after changing them. EuroScope lists what has changed when it closes.

To have other plugins such as UK Controller Plugin or RDF draw on it, allow them on the display type *Exeter Radar* or *RDS1600 Radar* in the same dialog.

EuroScope's own display settings, such as the list of fixes, airways and free text to show, have no effect on this display. What is on it is chosen with **MAPS** on the panel, and what is on each map with **MAPS > EDIT MAPS**, see [below](#changing-the-maps).

The maps come from the sector file that the open profile names, so they follow the AIRAC cycle. When that file has been replaced by a newer one, the newest is used. When the profile names none, or one that has been moved, the newest one of the UK controller pack is used. The chat area then says so. `.rds sector` chooses another file, and `41 Caution - No Sector File` in the message box means that none was found.

To update, close EuroScope and replace the DLL. Leave the `ESRDS1600_...txt` files next to it.

### New versions

When EuroScope starts, the plugin asks GitHub in the background which version is the latest, and says so in the `ESRDS1600` chat tab if there is a newer one. It downloads and replaces nothing by itself, and sends nothing about you or your EuroScope. If GitHub does not answer, it says nothing. GitHub only answers while this repository is public.

`.rds update` looks at once, and opens the page of the new version in your browser if there is one. `.rds update off` stops the look at the start, and `.rds update on` brings it back. That is kept with the plug-in settings of the profile.

### Coming from ESExeter

EuroScope knows a plugin by its name, so it takes this one for another plugin. Everything can be kept:

1. Close EuroScope.
2. Put `ESRDS1600.dll` in the folder that `ESExeter.dll` was in, and take the old one away. Files such as `ESExeter_MyMaps.txt` get their new names when the plugin starts for the first time.
3. In the profile (`.prf`), change `ESExeter.dll` to `ESRDS1600.dll` in the line that loads it. Or unload the old one and load the new one under **Other SET > Plug-ins**.
4. In each saved view (`.asr`), replace `PLUGIN:ESExeter:` by `PLUGIN:ESRDS1600:` in a text editor, before it is opened with the new plugin. Otherwise it begins with the usual settings.

The display types are still called **Exeter Radar** and **RDS1600 Radar**, and the commands still begin with `.rds`.

## Using it

EuroScope's own zoom and pan work as always, and the range and the compass follow.

| Action | Effect |
|---|---|
| Point at an aircraft | Full label: speed, type, destination, cleared level |
| Left click an aircraft | Select it. The menu changes to what can be done with it, and **TARGET** on the main menu goes back there |
| Right click an aircraft | Select it and open the handoff list |
| Left click the level or speed of the selected aircraft | EuroScope's list of levels or speeds |
| Drag a label | Move it. **LABELS > RESET MOVED** puts all of them back |
| Click a flag | Turn it on or off |

The line above the menu says what the mouse buttons do at the moment.

| Flag | When lit |
|---|---|
| DF | A line from the airfield to whoever is transmitting. Needs the [TrackAudio](https://github.com/pierr3/TrackAudio) voice client |
| SSR | Secondary plots and labels are shown |
| CCS | Labels have callsigns where EuroScope has a flight plan, otherwise codes |
| U/C | Labels have codes, whatever CCS says |
| O'RIDE | No filter counts: aircraft outside the levels have full labels too, and hidden codes are shown |

| Menu | |
|---|---|
| MAPS | The map. **EDIT MAPS** is for changing what is on each, see [below](#changing-the-maps). There is room for eleven maps, and **NUMBER** is for the others. **RNP FIXES** is for the approach fixes that maps 4 and 5 show, and **DANGER AREAS** for the parts of Dartmoor that are active, see below |
| QNH ENTRY | From the METAR of the airport until one is keyed in. Accepting nothing goes back to the METAR. All levels are flight levels while it is `----` |
| CODE CALLSIGN | Changes between codes and callsigns, as the flag CCS does |
| PAGE SELECT | What the inset shows: either final, the airfield or any point. **MAP** gives it a map of its own, otherwise it has the one of the main map. **FILTERS** puts the filter page there instead, see below, and **MODE S** the Mode S page, until a place for the map is chosen again. With the panel as a box, **OFF** takes it away |
| FILTER SELECT | Turns the upper level, the lower level and each of the ten code filters on and off, or all of them with **O'RIDE**. The button is lit while a code filter may be hiding aircraft |
| FILTER SETUP | The two levels, at first FL195 and FL000, and the code of each code filter with **IN** or **OUT** |
| LABELS | Where they are and what is in them |
| CHAN SELECT | Primary and secondary radar |
| RANGE +, RANGE - | **+** zooms in and **-** zooms out, to the next of 5, 10, 15, 20, 30, 40, 50, 60, 80, 100 and 120 nm |
| CURSOR CONTROL | Range and bearing lines between aircraft or places, and centring on the radar, a point or the selected aircraft |
| TRAILS VECTORS | |
| DEFAULT | **RESTORE** puts back everything that the menu sets, other than the QNH, the active danger areas and what is under ENG > DISPLAY SETTINGS |
| ALARM ACK | Takes away the messages there are now. One that ends and happens again is shown again. The label of an aircraft in an emergency stays red |
| ENG | Any range from 1 to 250 nm with **RANGE > OTHER**, the distance between the rings, the settings window, the weather displays and the airport |

**MAPS > RNP FIXES** is AUTO at first: the fixes of the runway at Exeter that is active for arrivals in EuroScope's list of active airports and runways. The button says which that is, and `--` when there is none, in which case no fixes are shown. 08, 26, BOTH and OFF do not depend on it. The button is there while the main map or the inset has such fixes to choose, which only Exeter has. Maps 6 and 7 always show those of the runway in their name.

**MAPS > DANGER AREAS** has the three parts of Dartmoor, D011A, B and C. Those that are lit are filled on the map. All three are at first, and what is chosen is saved with the view. At another airport it has the areas of that one. It does not know what is active on the day.

| Command | Effect |
|---|---|
| `.rds range 60`, `.rds map 3`, `.rds qnh 1013`, `.rds upper 245`, `.rds lower 0` | As if keyed in |
| `.rds cf2 7000 out on` | Set code filter 2. One word at a time works as well, as in `.rds cf2 off`. `a` is any digit |
| `.rds settings` | Open or close the settings window, as **ENG > DISPLAY SETTINGS** does |
| `.rds wind`, `.rds pressure`, `.rds rvr` | Show or hide the weather displays, as the buttons under **ENG** do |
| `.rds airport EGDY` | Change to another airport |
| `.rds edit` | Open the map editor, as **MAPS > EDIT MAPS** does |
| `.rds reload` | Read the maps and the sector file again, and say which file that is |
| `.rds sector` | Choose the sector file for the maps. It is kept with the profile. `.rds sector auto` goes back to the one of the profile |
| `.rds update` | Look for a [new version](#new-versions), and open its page in your browser if there is one |
| `.rds update off`, `.rds update on` | Whether to look when EuroScope starts |

### Panel as a box

Yeovilton and Southend have only the status part at the bottom right. A click on it opens the menu above it, and closes it again. The menu opens by itself when a number has to be keyed in. The Mode S page is at the top left, or whatever **PAGE SELECT** puts there. **Panel** in the settings window gives any airport any of the three layouts.

The Mode S page is about the selected aircraft, or about the one under the pointer when none is selected. EuroScope does not know the number of the receiver, the Mode S address or the accuracy of the time, so those lines stay empty.

### Filter page

**PAGE SELECT > FILTERS** shows all filters in place of the inset map.

![The filter page](docs/filters.png)

Here only the code 7000 is hidden.

| Row | |
|---|---|
| UFL, LFL | The upper and the lower level. Aircraft outside them keep their plot, with only `U` or `L` beside it |
| CF01 to CF10 | The code filters: a code, `IN` or `OUT`, and whether it is on. `A` in a code is any digit, so `04AA` is 0400 to 0477 |
| VF01 to VF08 | Always empty |

`OUT` hides the aircraft that have the code. `IN` shows only those, and more than one `IN` add up. Filter 1 is `AAAA IN ON` at first, which is every code. Turn it off to see only the codes of other `IN` filters. `OUT` always wins.

A click on ON or OFF, or on IN or OUT, changes it. A click on a level or a code opens the keypad. The filters work whether or not the page is shown, and are saved with the view.

A hidden aircraft has no plot, label or vector, and cannot be clicked. Its primary return stays while the primary radar is on, as that knows no codes. Never hidden are aircraft that squawk 7500, 7600 or 7700, ident, are tracked by you, are being handed to you, or are selected.

### Weather displays

Three small displays stand between the two radar screens at Exeter. Here every airport can have them. `.rds wind`, `.rds pressure` and `.rds rvr` show them, and so do the buttons under **ENG**. Drag them anywhere. The one that was clicked or dragged last is on top. One that is partly covered has to be clicked first, and can be dragged then. Their places are saved with the view, but not which is on top. On an ultrawide monitor with **Screen** at 16:10 there is room for all three beside the map.

All that they show is from the METAR of the airport that EuroScope receives, so it changes when a new one comes, once or twice an hour, and not every few seconds as at Exeter. What a METAR does not say is not filled in.

#### Wind

![The wind display](docs/wind.png)

This is the wind of the evening of the photograph, `17005KT 140V200`.

| Part | Shows |
|---|---|
| Title | The runway at the airport that is active for arrivals in EuroScope, otherwise the code of the airport. On the right the time of the METAR |
| 10 MNM, 10 MAX | Between which directions the wind varies, and the speed of the gusts |
| 2 AVG, and in the middle | Direction and speed. `CALM` below 1 knot, `VRB` when it has no direction |
| 2 HW/TW, 2 CW | Headwind `H` or tailwind `T`, and crosswind from the right `R` or left `L`, for that runway |
| Ring | The arrow is where the wind comes from, blue is how far it varies |
| Strip | The runway. The end with the stripes is the one for landing |

Directions are magnetic, in tens of degrees. The names of the rows are those of the real display, although the wind in a METAR is a mean over ten minutes and not over two. The lowest speed is always empty, and the variation and the gusts are most of the time.

#### Temperature and pressure

![The pressure display](docs/pressure.png)

The QNH here is always that of the METAR, also when another one has been keyed in on the radar. QFE is that of the threshold, 3 hPa less at Exeter, as the vMATS has it, and 2 less at Yeovilton, where the [chart](#minimum-altitudes-at-yeovilton) has its datum at 52 ft. At the others it is empty until you set it. A METAR leaves out the tenths that the real display has. Humidity is worked out from the temperature and the dewpoint. TL is the transition level for that QNH.

A right click on the display opens a menu for the QFE:

| Choice | |
|---|---|
| Enter hPa below QNH | A whole number from 0 to 200, then Enter. It is about 1 for every 28 ft that the threshold is above the sea, so 3 for 75 ft |
| Back to & | What came with the plugin for this airport |

It is kept for the airport in the same file as [changes to the maps](#changing-the-maps), so all profiles have it, and it stays when the plugin is updated.

#### RVR

![The RVR display](docs/rvr.png)

| Part | Shows |
|---|---|
| Top | The runway at the airport that is active for arrivals in EuroScope, `--` when there is none |
| TDZ | RVR where that runway begins, with `+` rising, `-` falling or `=` steady when the METAR says so |
| END | The same for its far end, when the METAR has a group for the opposite runway |
| MID | Only `ABV 2000`, as a METAR has no RVR for the middle |
| PW | Present weather, as `-RA BR`. `NSW` is no significant weather |
| Bottom | Date and time of the METAR |

`ABV 2000` is above 2000 m, and is there for all three when the visibility is 2000 m or more, because a METAR has no RVR then. `/////` is not known. That is so without a METAR, and in poor visibility for every part that the METAR has no RVR for.

The real one also has the setting of the runway lights at the top right, as `30%`, and the mark of its maker at the bottom left. EuroScope knows nothing of the lights, so that place is empty.

### Display settings

`.rds settings` opens this window, and closes it again. Everything in it takes effect at once. Drag it by its title.

![The settings window](docs/settings.png)

| Setting | |
|---|---|
| Font | Arial is the one that looks like the photographs |
| Panel text | 70 to 140 %. The status part grows with it, the inset gives way, and the buttons stay the same. Above 100 % the panel gets wider too |
| Map text | 50 to 200 %. Names, symbols, altitudes and the numbers of the compass. Unlike the text on the panel, they and the labels stay as they are when the chat of EuroScope is opened or closed |
| Label text | 50 to 200 %. Labels, plots and vectors. **LABELS > LARGE** adds a quarter to it |
| Weather size | 60 to 200 %, for all three weather displays |
| Text edges | SHARP as on the real display, or SMOOTH |
| Cursor | The arrow of Windows, or the four-armed cross of the real display |
| Clutter | Stray echoes on the primary radar, as in the wide photograph. They mean nothing. Needs the primary radar, under **CHAN SELECT** |
| Screen | 16:10 is the shape of the real monitor. On a wider screen the sides are then black, which is a good place for EuroScope's lists and for the weather displays. **CENTRE RADAR** puts the radar in the middle of the map beside the panel at 16:10, and in the middle of the screen at FULL |
| Wind, Pressure, RVR | The weather displays |
| Compass | The ring with the bearings, which Yeovilton and Southend do not have |
| Panel | LEFT as at Exeter, RIGHT as at Teesside, or [BOX](#panel-as-a-box) as at Yeovilton and Southend |

RESET puts back these fourteen as they are usual at the airport, and the places of the weather displays, and nothing else. At 100 % the names on the map are a little larger than on the real display, where they are hard to read on a screen with fewer pixels.

### Made for VATSIM

The real display has none of these: callsigns underlined when you are tracking the aircraft, a blinking callsign for a handoff to you, the selected aircraft in yellow, the menu for the selected aircraft, and the time of the METAR on the wind and pressure displays. At 16:10 the radar is centred on the map beside the panel. In the photographs it is in the middle of the whole monitor, so that the panel touches the compass.

Nor are these in the photographs: Berry Head CTA 2 east of the airway, with the area south of it, wherever the airway is shown, and the bases of all airspace within 150 nm of Exeter, on maps 4, 5 and 9. Both are from the sector file, which has the bases as free text. `FL105*` with an asterisk is airspace that is not always active. A base gives way to other names, so it may be a little above or below its place.

Aircraft below 40 knots are left out, as by the moving target filter of a radar. That includes a helicopter in the hover.

## Why it draws its own screen

Like vParkAir, it registers a display type of its own without EuroScope's radar content. An overlay on the standard radar would have been less work, but EuroScope's tags, symbols and maps cannot be made to look like this, and they would show through.

Unlike a screen that is wholly its own, it stays geo-referenced. Zoom, pan, lists and other plugins then keep working. The price is that EuroScope stretches the UK map to be right at 53 degrees north, so the compass at Exeter is about 5 % narrower than it is high. When EuroScope has no sector file loaded it stretches the map far more, so an oval much wider than it is high means the profile did not find its sector file. All distances and bearings are right, and the inset is true to scale.

## Changing the maps

**MAPS > EDIT MAPS** or `.rds edit` opens the map editor. It works like the display settings of EuroScope: what has a tick is on the map.

![The map editor](docs/editor.png)

| Part | |
|---|---|
| Map | The map to change. The radar shows the same one |
| Name | As on the button of the map and in the status part |
| Find | Shows only what has these letters in its name |
| List | **Exeter layers**, or those of the other airport, is what the maps are made of at first. The rest is all that the sector file has within 150 nm of it: airports, runway centrelines, VORs, NDBs, fixes, airspace, airways, SIDs, STARs, geography and free text. A click on a box, or the space bar, changes it. A grey tick means that only a part of the group is on the map |
| New, Copy | Another map, empty or like this one |
| Restore original, Delete map | Puts a map that came with the plugin back as it was, or takes away one that you made |
| Undo | One change back, up to when the window was opened |

A change shows on the radar at once and is saved at once. It is for that map only, so a fix that is taken off map 4 stays on map 5. What is ticked as part of a layer looks as it does there. The rest has the colours of the most similar thing on the display.

The ticks of the RNP fixes mean that they can be shown. **RNP fixes of the runway in use** has those of both runways, and **MAPS > RNP FIXES** says which of them there are at the moment. **RNP fixes 08** and **RNP fixes 26** are always shown on a map that has only them.

The changes are in `ESRDS1600_MyMaps.txt` beside the DLL, and for other airports in a file with their code, see [above](#where-everything-is-kept). All profiles that load the plugin from there have them, and they stay when the plugin is updated. The file has only the maps that were changed, and the QFE if you [set one](#temperature-and-pressure). It is gone when there is neither. Without it all maps are as they came. A map that was changed does not follow later changes to the one that came with the plugin, until it is restored. When something that you added is no longer in the sector file, the message box says so, and it is under **Not found** at the end of the list, where it can be taken off.

A line in that file can be changed by hand, for another colour or style, and `.rds reload` reads it again:

```
WITH:FIX:LUFMA:fix_minor:OPEN:PLAIN
```

### The map file

[ESRDS1600_Maps.txt](ESRDS1600/ESRDS1600_Maps.txt) has the colours, layers and maps, and explains itself. It is built into the plugin. A copy beside the DLL is used instead, and `.rds reload` reads it again. Such a copy stays as it is when the plugin is updated, so delete it or make a new one then. A name that is missing from the sector file is reported in the message box.

What EuroScope lists in its display settings can be added to a layer by the same name. This line puts an area on every map that has the layer it is in:

```
LINES:AIRSPACE:Berry Head CTA (Conditional):airway:SOLID:1
```

and this one free text, here every group with *Airspace Bases* in its name:

```
TEXTS:*Airspace Bases*:PLAIN:base
```

The `MAP` lines at the end of the file say which layers each map has. A map that was changed with the map editor is as `ESRDS1600_MyMaps.txt` says instead.

The files of the other airports have the same lines, and some that Exeter does not need. They can be used in all of them:

| Line | |
|---|---|
| `RADAR:EGDY:60` | The radar head by the name of a place in the sector file |
| `RUNWAY:08` | The runway that comes first on the panel |
| `QFE:3` | How many hPa the QFE is below the QNH |
| `RINGS:DASH:NUMBERED` | Range rings as `DOT` or `DASH`, and `NUMBERED` or `PLAIN` |
| `SET:Range:20` | What a new display has. The names are those in a saved view without `Exeter` in front |
| `FILL:AIRSPACE:One CTA\|Two CTA:cta:40` | Areas from the sector file, filled as one, with the colour and how much of it in per cent |
| `SHAPE:zone:40:name:51.0,-2.6:51.1,-2.6:51.1,-2.5` | A filled area with these corners |
| `DISC:zone:40:name:51.0,-2.6:3` | A filled circle with its radius in nm |
| `CIRCLE:smaa:SOLID:1:name:51.0,-2.6:8:350:30` | A circle, or without the last two the whole of it. They are true bearings, clockwise |
| `RUNWAYS:EGDI:fix` | The runways of an airport as lines |
| `MARK:TEXT:51.0:-2.6:1800:chart_text` | Only a text, or a large one with `LARGE` |
| `CENTRELINE:EGDY:10:centreline:5` | With a long tick every 5 nm in place of every 2 |
| `AREA:AIRSPACE:EGD012:danger:D012:45` | With how much of the colour in per cent |
| `IFANY:LINES:AIRSPACE:EGDY*:cta:SOLID:1` | Any of these lines, without a message when the sector file does not have it |

The colours `panel`, `page`, `page_title`, `page_line`, `page_text`, `page_value`, `message_text` and `flag_text` are for panels that are not in the colour of the map. The last is for text on what is lit. Without them those of the map and the panel are used.

The northern boundary is a line of nine points in that file, which are corners of the Cardiff and Bristol CTAs in the sector file of AIRAC 2026/13. The whole of both is on map 9. The long line east of Exeter on map 4 is three points, which are corners of the West and Southern CTAs. Neither follows the AIRAC cycle, so check them when those change. The unit tests compare the eastern one with the sector file.

Towns, airstrips and masts are not in the sector file. They were read off the photograph and are within about 0.3 nm, so do not vector by them.

## Building

Open `ESRDS1600.sln` in Visual Studio, or run MSBuild with `Release` and `Win32`. EuroScope is a 32 bit program, so there is no other platform.

`tests\build.ps1` builds the tests into `tests\bin`:

| Program | Checks |
|---|---|
| `unit_tests.exe <sector file> <map file>` | Geometry, menu, filters, settings window, weather displays, cursor, labels, messages, the three layouts, changes to the maps and to the QFE, version numbers, that the minimum altitudes of Yeovilton have no gaps and are the ten of the chart, and that the sector file has every name that the maps of each airport use |
| `adapter\run.exe <ESRDS1600.dll> <sector file> <folder>` | The finished plugin in a stand-in for EuroScope: opening, clicking, dragging, saving, the map editor, changing the airport, the look for a new version without going online, unloading. With `display`, `more`, `maps`, `airports` or `updates` behind it, it runs only that part. All five can run at the same time with a folder for each, and take about half a minute then |
| `direction_finder.exe <port> <seconds>` | The direction finder, against `node tests\fake_trackaudio.js <port>` |
| `render.exe <sector file> <map file> <picture.bmp>` | Draws the display with example traffic |

| Files | Part |
|---|---|
| `Plugin`, `RadarScreen`, `TrafficSource` | The only ones that know EuroScope |
| `Airports` | Which files an airport has, and which airport a profile is for |
| `Console`, `Settings`, `SettingsWindow` | What is set, and what a click means |
| `Painter`, `Layout`, `Label`, `Alerts` | What is drawn |
| `Metar`, `Instruments` | The weather, and what the three weather displays show of it |
| `MapSet`, `Sector` | Video maps from the map file and the sector file |
| `MapEdit`, `MapEditor` | What can be ticked and what a tick changes, and the window for it |
| `View`, `Geo` | From places to pixels |
| `CrossCursor` | The cursor of the real display |
| `DirectionFinder`, `WebSocket` | Who is transmitting |
| `Updates` | Which version is the latest |
