// The eight maps. Coordinates are kilometres from each map's origin, x north and z east, measured off the charts
// (latitude and longitude differences); mountains and runways are where the charts put them, sized to match.
#include "Maps.hpp"
#include "Mission.hpp"

#include <map>
#include <mutex>

namespace pac {

namespace {

V3 K(float xkm, float zkm) { return {xkm * 1000.0f, 0, zkm * 1000.0f}; }
using KmList = std::initializer_list<std::pair<float, float>>;
std::vector<V3> pts(KmList l) {
    std::vector<V3> v;
    for (const auto& p : l) v.push_back(K(p.first, p.second));
    return v;
}
float deg(float d) { return d * kDeg; }

LandShape poly(ShapeRole r, std::vector<V3> p, float h = 0, float scaleKm = 0, bool top = false) {
    LandShape s; s.role = r; s.pts = std::move(p); s.h = h; s.scale = scaleKm * 1000.0f; s.top = top; return s;
}
LandShape strip(ShapeRole r, std::vector<V3> p, float halfWidthKm, float h = 0, bool top = false) {
    LandShape s; s.role = r; s.pts = std::move(p); s.width = halfWidthKm * 1000.0f; s.h = h; s.top = top; return s;
}
LandShape ell(ShapeRole r, V3 c, float rxKm, float rzKm, float rotDeg, float h = 0, bool top = false) {
    LandShape s; s.role = r; s.c = c; s.rx = rxKm * 1000.0f; s.rz = rzKm * 1000.0f; s.rot = deg(rotDeg); s.h = h; s.top = top; return s;
}
// a closed ring of points round an outline (atoll reefs)
std::vector<V3> closed(std::vector<V3> p) { p.push_back(p.front()); return p; }
std::vector<V3> shrink(const std::vector<V3>& p, float k) {
    V3 c{};
    for (const V3& q : p) c += q;
    c = c / float(p.size());
    std::vector<V3> o;
    for (const V3& q : p) o.push_back(c + (q - c) * k);
    return o;
}
FieldSpec field(V3 c, float headingDeg, float length, bool main, int campSide = 1) {
    FieldSpec f; f.c = c; f.heading = deg(headingDeg); f.length = length; f.main = main; f.campSide = campSide; return f;
}
IslandSpec::Window window(V3 c, float halfKm) { return {c, halfKm * 1000.0f, 25}; }
V3 bearing(float deg_, float km) { return K(std::cos(deg(deg_)) * km, std::sin(deg(deg_)) * km); }

// ---------------- Midway, 4 June 1942 ----------------
MapDef midway() {
    MapDef m{MapId::Midway, "midway", "Midway Islands", "4 June 1942",
             "Midway Atoll: a ring of reef ten kilometres across with two low islands inside it. Eastern Island carries the "
             "airfield, Sand Island the seaplane base and most of the Marine garrison. Four Japanese carriers are coming from "
             "the north-west to take it; the American carriers wait to the north-east."};
    MapIsland a;
    IslandSpec& s = a.spec;
    s.name = "Midway"; s.owner = Nation::USN; s.style = 1; s.center = K(0, 0); s.half = 6500; s.cell = 25; s.rough = 0.35f; s.trees = 0.3f;
    std::vector<V3> rim;   // from the far side of the channel through the reef on the south-west, all the way round
    for (int k = 0; k <= 36; ++k) {
        const float t = deg(215) + float(k) / 36.0f * deg(340);
        rim.push_back(K(0.2f + 4.55f * std::cos(t), 0.1f + 4.85f * std::sin(t)));
    }
    s.shapes.push_back(strip(ShapeRole::Reef, rim, 0.22f));
    s.shapes.push_back(ell(ShapeRole::Water, K(0.2f, 0.1f), 4.45f, 4.75f, 0, 5));
    // Sand Island (west) and Eastern Island, inside the southern rim
    s.shapes.push_back(poly(ShapeRole::Land, pts({{-2.45f, -2.6f}, {-2.55f, -1.25f}, {-2.95f, -0.3f}, {-3.6f, -0.1f}, {-4.15f, -0.6f},
                                                  {-4.25f, -1.8f}, {-3.9f, -2.8f}, {-3.05f, -3.0f}}), 0, 0, true));
    s.shapes.push_back(poly(ShapeRole::Land, pts({{-3.0f, 1.0f}, {-3.1f, 2.3f}, {-3.6f, 2.85f}, {-4.1f, 2.25f}, {-4.05f, 1.1f}, {-3.6f, 0.75f}}), 0, 0, true));
    s.fields.push_back(field(K(-3.55f, 1.75f), 60, 1150, true, 1));
    s.fields.push_back(field(K(-3.6f, 1.85f), 140, 950, false));
    s.hasCamp = true; s.camp = K(-3.3f, -1.55f);
    s.hasBeach = true; s.beach = K(-4.2f, -1.3f); s.beachHeading = 0;
    a.infantry = 48; a.trucks = 6; a.tanks = 2; a.parked = 12; a.aa = true; a.field = "the airfield on Eastern Island";
    m.islands.push_back(a);
    m.station[int(Nation::USN)] = bearing(45, 90);
    m.station[int(Nation::IJN)] = bearing(320, 120);
    m.windFrom = deg(60); m.windKts = 9;
    m.invasion = 0; m.landers = "the Special Naval Landing Force";
    m.surface[int(Nation::IJN)] = bearing(255, 38);
    m.surface[int(Nation::USN)] = bearing(15, 22);
    m.half = 130000;
    return m;
}

// ---------------- Pearl Harbor, 7 December 1941 ----------------
MapDef pearl() {
    MapDef m{MapId::PearlHarbor, "pearl", "Pearl Harbor", "7 December 1941",
             "Oahu on a Sunday morning: the battleships moored in pairs along Ford Island, the Army's aircraft parked wingtip "
             "to wingtip at Hickam and Wheeler, the Navy's at Ford Island and Kaneohe. The Waianae and Koolau ranges wall in "
             "the central plain of cane and pineapple. Six Japanese carriers are 200 miles to the north."};
    MapIsland a;
    IslandSpec& s = a.spec;
    s.name = "Oahu"; s.owner = Nation::USN; s.style = 3; s.center = K(13.5f, -0.6f); s.half = 35000; s.cell = 125; s.rough = 0.55f;
    s.shapes.push_back(poly(ShapeRole::Land, pts({
        {23.4f, -33.1f}, {24.0f, -28.0f}, {24.2f, -23.8f}, {25.0f, -14.5f}, {28.5f, -10.8f}, {32.5f, -7.5f}, {38.4f, -2.4f}, {36.5f, 0.6f},
        {30.6f, 4.1f}, {26.5f, 6.8f}, {21.0f, 10.5f}, {18.6f, 12.6f}, {13.5f, 13.8f}, {11.5f, 17.5f}, {10.6f, 21.8f}, {5.5f, 22.5f},
        {2.5f, 25.5f}, {-1.5f, 27.0f}, {-6.0f, 31.8f}, {-11.0f, 27.6f}, {-9.6f, 22.5f}, {-10.5f, 18.6f}, {-11.6f, 15.6f}, {-9.2f, 12.6f},
        {-7.0f, 9.5f}, {-6.4f, 6.5f}, {-5.9f, 2.6f}, {-5.65f, 0.1f}, {-5.8f, -1.2f}, {-6.4f, -6.0f}, {-7.2f, -14.5f}, {-3.0f, -20.5f},
        {0.5f, -22.5f}, {5.8f, -25.2f}, {11.5f, -27.8f}, {15.5f, -29.5f}, {19.5f, -31.8f}})));
    // the harbour: the entrance channel, East Loch round Ford Island, Middle and West Lochs, the submarine base
    s.shapes.push_back(strip(ShapeRole::Water, pts({{-7.2f, -0.55f}, {-4.6f, -0.6f}, {-3.2f, -0.6f}}), 0.2f, 14));
    s.shapes.push_back(poly(ShapeRole::Water, pts({{-3.3f, -1.4f}, {-3.0f, 1.2f}, {-1.6f, 2.6f}, {0.5f, 2.9f}, {2.4f, 1.8f}, {2.8f, 0.2f},
                                                   {1.8f, -1.4f}, {0.4f, -1.9f}, {-1.6f, -1.8f}}), 14));
    s.shapes.push_back(ell(ShapeRole::Water, K(2.7f, -2.7f), 1.5f, 0.75f, 30, 12));
    s.shapes.push_back(strip(ShapeRole::Water, pts({{1.4f, -1.2f}, {2.1f, -2.2f}}), 0.25f, 12));
    s.shapes.push_back(strip(ShapeRole::Water, pts({{-3.3f, -1.0f}, {-2.5f, -2.6f}, {-1.2f, -3.8f}, {0.6f, -5.2f}, {1.8f, -5.6f}}), 0.42f, 12));
    s.shapes.push_back(strip(ShapeRole::Water, pts({{-2.0f, 1.4f}, {-1.4f, 2.9f}}), 0.17f, 12));
    s.shapes.push_back(poly(ShapeRole::Land, pts({{-0.9f, -0.9f}, {-1.1f, 0.1f}, {-0.6f, 0.9f}, {0.3f, 1.2f}, {1.0f, 0.6f}, {1.0f, -0.4f}, {0.4f, -1.1f}}), 0, 0, true));
    // the ranges, the Schofield plateau, the craters
    s.shapes.push_back(strip(ShapeRole::Hill, pts({{22.5f, -31.0f}, {17.5f, -24.5f}, {14.5f, -19.6f}, {8.0f, -19.8f}, {2.0f, -19.2f}, {-2.0f, -18.2f}}), 4.6f, 820));
    s.shapes.push_back(ell(ShapeRole::Hill, K(15.9f, -19.0f), 2.6f, 2.6f, 0, 380));
    s.shapes.push_back(strip(ShapeRole::Hill, pts({{35.0f, -1.2f}, {27.0f, 3.2f}, {20.0f, 8.6f}, {13.0f, 12.0f}, {6.0f, 16.6f}, {0.0f, 20.6f}, {-5.0f, 26.0f}}), 4.8f, 760));
    s.shapes.push_back(ell(ShapeRole::Hill, K(12.0f, -7.0f), 9.0f, 5.0f, 20, 230));
    s.shapes.push_back(ell(ShapeRole::Cone, K(-11.0f, 15.5f), 0.85f, 0.85f, 0, 220));
    s.shapes.push_back(ell(ShapeRole::Cone, K(-5.2f, 10.2f), 0.5f, 0.5f, 0, 140));
    s.shapes.push_back(ell(ShapeRole::Cone, K(-10.5f, 26.0f), 0.8f, 0.8f, 0, 190));
    s.shapes.push_back(ell(ShapeRole::Cone, K(-9.4f, 27.6f), 0.9f, 0.9f, 0, 330));
    // Hickam (the Army's bombers), Ford Island, Wheeler, Ewa, Kaneohe
    s.fields.push_back(field(K(-4.4f, 2.2f), 60, 1600, true, -1));
    s.fields.push_back(field(K(-0.1f, 0.1f), 45, 1050, false));
    s.fields.push_back(field(K(12.9f, -8.3f), 60, 1300, false));
    s.fields.push_back(field(K(-3.8f, -9.3f), 110, 1200, false));
    s.fields.push_back(field(K(9.8f, 20.4f), 40, 1150, false));
    s.detail.push_back(window(K(-2.0f, 0.5f), 5.5f));
    a.infantry = 40; a.trucks = 8; a.tanks = 2; a.parked = 14; a.aa = true; a.field = "Hickam Field";
    m.islands.push_back(a);
    // Battleship Row along Ford Island's south-east shore, a cruiser and a destroyer in the harbour
    m.anchored[int(Nation::USN)] = {
        {ShipClass::Iowa, "USS California", K(-1.24f, 0.41f), deg(238)},
        {ShipClass::Iowa, "USS Maryland", K(-1.06f, 0.69f), deg(238)},
        {ShipClass::Iowa, "USS Oklahoma", K(-1.12f, 0.73f), deg(238)},
        {ShipClass::Iowa, "USS Tennessee", K(-0.89f, 0.97f), deg(238)},
        {ShipClass::Iowa, "USS West Virginia", K(-0.95f, 1.01f), deg(238)},
        {ShipClass::Iowa, "USS Arizona", K(-0.37f, 1.27f), deg(198)},
        {ShipClass::Iowa, "USS Nevada", K(0.03f, 1.41f), deg(198)},
        {ShipClass::Cleveland, "USS Helena", K(-2.2f, 0.3f), deg(20)},
        {ShipClass::Fletcher, "USS Shaw", K(-2.0f, -0.9f), deg(100)},
    };
    m.anchorage[int(Nation::USN)] = "Battleship Row";
    m.station[int(Nation::USN)] = K(-20, -80);
    m.station[int(Nation::IJN)] = K(110, -20);
    m.windFrom = deg(60); m.windKts = 10;
    m.surface[int(Nation::IJN)] = K(60, -15);
    m.surface[int(Nation::USN)] = K(-16, 4);
    m.half = 140000;
    return m;
}

// ---------------- Guadalcanal, 7 August 1942 ----------------
MapDef guadalcanal() {
    MapDef m{MapId::Guadalcanal, "guadalcanal", "Guadalcanal", "7 August 1942",
             "Operation Watchtower. The Marines land at Red Beach, east of Lunga Point, to take the airfield the Japanese are "
             "building on the Lunga plain; across the Sound, Tulagi's seaplane base. Behind the coast the jungle climbs to "
             "mountains over 2,000 metres. Savo Island stands in the western entrance."};
    {
        MapIsland a;
        IslandSpec& s = a.spec;
        s.name = "Guadalcanal"; s.owner = Nation::IJN; s.style = 0; s.center = K(-17, 0); s.half = 50000; s.cell = 175; s.rough = 0.7f;
        s.shapes.push_back(poly(ShapeRole::Land, pts({
            {16.6f, -38.3f}, {12.0f, -33.0f}, {6.0f, -25.0f}, {1.0f, -18.0f}, {-2.2f, -13.1f}, {-3.0f, -10.9f}, {-1.6f, -6.0f}, {-0.4f, -2.5f},
            {0.3f, 0.0f}, {-0.8f, 3.0f}, {-1.6f, 6.5f}, {-2.0f, 8.8f}, {0.8f, 12.0f}, {0.0f, 18.0f}, {-0.6f, 25.5f}, {-4.0f, 33.0f},
            {-9.0f, 40.0f}, {-14.4f, 47.0f}, {-25.0f, 49.0f}, {-40.0f, 48.5f}, {-50.9f, 38.3f}, {-47.6f, 5.5f}, {-38.7f, -21.9f},
            {-22.0f, -36.0f}, {0.0f, -47.0f}, {8.0f, -44.0f}})));
        s.shapes.push_back(strip(ShapeRole::Hill, pts({{-12.0f, -38.0f}, {-22.0f, -28.0f}, {-30.0f, -10.0f}, {-34.0f, 4.0f}, {-38.0f, 24.0f}, {-41.0f, 42.0f}}), 10.0f, 1450));
        s.shapes.push_back(ell(ShapeRole::Hill, K(-33.0f, 2.0f), 6.0f, 6.0f, 0, 800));
        s.shapes.push_back(ell(ShapeRole::Hill, K(-6.0f, -3.5f), 2.0f, 2.0f, 0, 380));    // Mount Austen
        s.shapes.push_back(ell(ShapeRole::Hill, K(-4.6f, 1.8f), 1.2f, 0.4f, 0, 90));      // the ridge south of the field
        s.fields.push_back(field(K(-2.4f, 0.6f), 60, 1100, true, -1));
        s.detail.push_back(window(K(-2.5f, 4.0f), 6.0f));
        s.hasBeach = true; s.beach = K(-2.05f, 8.8f); s.beachHeading = kPi;
        a.infantry = 48; a.trucks = 6; a.tanks = 2; a.parked = 6; a.aa = true; a.field = "the Lunga airfield";
        m.islands.push_back(a);
    }
    {
        MapIsland a;
        IslandSpec& s = a.spec;
        s.name = "Savo"; s.owner = Nation::IJN; s.style = 0; s.center = K(29.9f, -26.3f); s.half = 4500; s.cell = 25; s.rough = 0.4f;
        s.shapes.push_back(ell(ShapeRole::Land, K(29.9f, -26.3f), 2.9f, 3.1f, 20));
        s.shapes.push_back(ell(ShapeRole::Cone, K(29.95f, -26.25f), 2.6f, 2.7f, 20, 450));
        m.islands.push_back(a);
    }
    {
        MapIsland a;
        IslandSpec& s = a.spec;
        s.name = "Florida"; s.owner = Nation::IJN; s.style = 0; s.center = K(38, 20); s.half = 22000; s.cell = 100; s.rough = 0.6f;
        s.shapes.push_back(poly(ShapeRole::Land, pts({{33.0f, 4.0f}, {40.0f, 2.0f}, {45.0f, 8.0f}, {46.0f, 20.0f}, {44.0f, 33.0f}, {38.0f, 40.0f},
                                                      {33.0f, 36.0f}, {31.0f, 26.0f}, {30.5f, 15.0f}, {31.5f, 8.0f}})));
        s.shapes.push_back(ell(ShapeRole::Water, K(34.6f, 12.2f), 1.8f, 2.6f, 0, 30));    // Tulagi harbour
        s.shapes.push_back(strip(ShapeRole::Land, pts({{33.9f, 9.5f}, {32.6f, 12.3f}}), 0.45f, 0, true));   // Tulagi
        s.shapes.push_back(ell(ShapeRole::Land, K(32.1f, 15.3f), 0.35f, 0.5f, 0, 0, true));                // Gavutu and Tanambogo
        s.shapes.push_back(strip(ShapeRole::Hill, pts({{36.0f, 6.0f}, {40.0f, 14.0f}, {41.0f, 26.0f}, {39.0f, 34.0f}}), 4.0f, 380));
        s.hasCamp = true; s.camp = K(33.3f, 10.9f);
        s.hasBeach = true; s.beach = K(32.8f, 10.6f); s.beachHeading = deg(40);
        a.infantry = 24;
        m.islands.push_back(a);
    }
    m.station[int(Nation::USN)] = K(-30, -75);
    m.station[int(Nation::IJN)] = K(95, 0);
    m.windFrom = deg(120); m.windKts = 9;
    m.invasion = 0;
    m.surface[int(Nation::IJN)] = K(22, -14);
    m.surface[int(Nation::USN)] = K(10, -6);
    m.half = 120000;
    return m;
}

// ---------------- Iwo Jima, 19 February 1945 ----------------
V3 iwo(float u, float v) {   // the island's own frame: u along its axis (toward 040), v across it (toward 130)
    const float a = deg(40);
    return K(u * std::cos(a) - v * std::sin(a), u * std::sin(a) + v * std::cos(a));
}
MapDef iwoJima() {
    MapDef m{MapId::IwoJima, "iwojima", "Iwo Jima", "19 February 1945",
             "Eight kilometres of volcanic ash and rock: Mount Suribachi at the south-west tip, the Motoyama plateau in the "
             "north, two airfields between. The Marines land on the black-sand beaches of the south-east shore; 21,000 "
             "Japanese wait underground, in bunkers and caves."};
    MapIsland a;
    IslandSpec& s = a.spec;
    s.name = "Iwo Jima"; s.owner = Nation::IJN; s.style = 2; s.center = K(0, 0); s.half = 5500; s.cell = 25; s.rough = 0.3f; s.fringe = 0;
    const std::pair<float, float> uv[] = {
        {-4.3f, 0.0f}, {-4.2f, -0.35f}, {-3.75f, -0.62f}, {-3.25f, -0.5f}, {-3.0f, -0.45f}, {-2.0f, -0.9f}, {-1.0f, -1.35f}, {0.0f, -1.7f},
        {1.0f, -1.95f}, {2.0f, -2.05f}, {3.0f, -1.85f}, {3.7f, -1.25f}, {4.1f, -0.4f}, {4.15f, 0.3f}, {3.8f, 1.2f}, {3.0f, 1.8f}, {2.0f, 2.0f},
        {1.0f, 1.9f}, {0.0f, 1.6f}, {-1.0f, 1.3f}, {-2.0f, 0.95f}, {-3.0f, 0.5f}, {-3.25f, 0.5f}, {-3.75f, 0.62f}, {-4.2f, 0.35f}};
    std::vector<V3> outline;
    for (const auto& p : uv) outline.push_back(iwo(p.first, p.second));
    s.shapes.push_back(poly(ShapeRole::Land, outline));
    s.shapes.push_back(ell(ShapeRole::Cone, iwo(-3.75f, 0.0f), 0.62f, 0.62f, 0, 160));                 // Suribachi
    s.shapes.push_back(ell(ShapeRole::Hill, iwo(1.8f, 0.0f), 2.3f, 1.7f, 40, 95));                       // the Motoyama plateau
    s.shapes.push_back(ell(ShapeRole::Hill, iwo(3.0f, 0.6f), 0.7f, 0.6f, 0, 40));                        // Hill 382, the Meat Grinder
    s.fields.push_back(field(iwo(-1.3f, 0.1f), 30, 1450, true, -1));                                     // Motoyama No. 1
    s.fields.push_back(field(iwo(1.0f, -0.1f), 25, 1450, false));                                        // Motoyama No. 2
    s.hasBeach = true; s.beach = iwo(-2.2f, 1.0f); s.beachHeading = deg(310);
    a.infantry = 80; a.trucks = 4; a.tanks = 3; a.parked = 8; a.aa = true; a.field = "Motoyama No. 1 airfield";
    m.islands.push_back(a);
    m.station[int(Nation::USN)] = K(-20, 55);
    m.station[int(Nation::IJN)] = K(80, -40);
    m.windFrom = deg(330); m.windKts = 12;
    m.invasion = 0;
    m.surface[int(Nation::IJN)] = K(36, -28);
    m.surface[int(Nation::USN)] = K(-10, 13);
    m.half = 100000;
    return m;
}

// ---------------- Makin Atoll, 20 November 1943 ----------------
MapDef makin() {
    MapDef m{MapId::Makin, "makin", "Makin Atoll", "20 November 1943",
             "Butaritari, the northernmost of the Gilberts: a triangle of reef round a lagoon, the long, narrow main island "
             "along its south side, palms everywhere. The Army lands on the Red Beaches at the western tip and on Yellow Beach "
             "in the lagoon; the Japanese hold the middle of the island behind tank barriers."};
    MapIsland a;
    IslandSpec& s = a.spec;
    s.name = "Butaritari"; s.owner = Nation::IJN; s.style = 1; s.center = K(7, 9); s.half = 17000; s.cell = 75; s.rough = 0.25f;
    const std::vector<V3> rim = pts({{0.2f, -0.8f}, {-1.4f, 6.0f}, {-1.8f, 12.5f}, {1.0f, 16.5f}, {6.0f, 19.5f}, {12.0f, 21.0f}, {16.0f, 18.0f},
                                     {15.0f, 10.0f}, {12.0f, 3.0f}, {6.0f, -1.5f}});
    s.shapes.push_back(strip(ShapeRole::Reef, closed(rim), 0.35f));
    s.shapes.push_back(poly(ShapeRole::Water, shrink(rim, 0.97f), 7));
    s.shapes.push_back(strip(ShapeRole::Land, pts({{0.1f, -0.45f}, {-0.5f, 2.5f}, {-1.1f, 6.0f}, {-1.5f, 10.0f}, {-1.6f, 12.5f}, {-0.6f, 14.6f}, {1.2f, 16.4f}}), 0.28f, 0, true));
    s.shapes.push_back(strip(ShapeRole::Land, pts({{3.6f, 18.3f}, {6.0f, 19.4f}, {8.0f, 20.1f}}), 0.15f, 0, true));     // Kuma
    s.shapes.push_back(strip(ShapeRole::Land, pts({{12.8f, 20.6f}, {15.4f, 18.6f}}), 0.12f, 0, true));
    s.shapes.push_back(strip(ShapeRole::Land, pts({{9.5f, 0.6f}, {11.8f, 2.9f}}), 0.12f, 0, true));
    s.detail.push_back(window(K(0, 3), 4.0f));
    s.hasCamp = true; s.camp = K(-0.8f, 4.2f);
    s.hasBeach = true; s.beach = K(0.05f, -0.7f); s.beachHeading = deg(100);
    a.infantry = 40; a.trucks = 2; a.tanks = 0; a.aa = true;
    m.islands.push_back(a);
    m.station[int(Nation::USN)] = K(-40, 10);
    m.station[int(Nation::IJN)] = K(85, -50);
    m.windFrom = deg(80); m.windKts = 10;
    m.invasion = 0; m.landers = "the 27th Infantry Division";
    m.surface[int(Nation::IJN)] = K(40, -25);
    m.surface[int(Nation::USN)] = K(-6, -9);
    m.half = 110000;
    return m;
}

// ---------------- Micronesia: Truk Lagoon, 17 February 1944 ----------------
MapDef truk() {
    MapDef m{MapId::Micronesia, "truk", "Micronesia: Truk Lagoon", "17 February 1944",
             "Truk in the Carolines, the Combined Fleet's anchorage: a barrier reef sixty kilometres round enclosing a deep "
             "lagoon and its high green islands. Eten has been flattened into a runway; Dublon is the naval base; Moen and "
             "Param have fields of their own. Ships lie at anchor off Dublon. Operation Hailstone is coming."};
    MapIsland a;
    IslandSpec& s = a.spec;
    s.name = "Truk"; s.owner = Nation::IJN; s.style = 0; s.center = K(0, 0); s.half = 33000; s.cell = 100; s.rough = 0.4f;
    const std::vector<V3> rim = pts({{30, -6}, {26, 10}, {16, 22}, {2, 28}, {-14, 26}, {-26, 16}, {-30, 0}, {-25, -16}, {-14, -26}, {0, -30},
                                     {16, -24}, {27, -14}});
    s.shapes.push_back(strip(ShapeRole::Reef, closed(rim), 0.4f));
    s.shapes.push_back(poly(ShapeRole::Water, shrink(rim, 0.98f), 40));
    // Moen, Dublon, Eten, Fefan, Uman, Param, Udot, Tol
    s.shapes.push_back(poly(ShapeRole::Land, pts({{6.4f, 7.0f}, {6.0f, 9.2f}, {4.4f, 10.0f}, {2.6f, 9.4f}, {1.6f, 8.0f}, {2.0f, 6.4f}, {3.6f, 5.6f}, {5.4f, 5.8f}}), 0, 0, true));
    s.shapes.push_back(ell(ShapeRole::Hill, K(4.0f, 8.2f), 1.6f, 1.6f, 0, 300));
    s.shapes.push_back(ell(ShapeRole::Land, K(-6.6f, 12.0f), 1.6f, 1.9f, 30, 0, true));
    s.shapes.push_back(ell(ShapeRole::Hill, K(-6.6f, 12.1f), 1.3f, 1.5f, 30, 310));
    s.shapes.push_back(ell(ShapeRole::Land, K(-7.8f, 9.6f), 0.35f, 0.75f, 70, 0, true));
    s.shapes.push_back(ell(ShapeRole::Land, K(-8.8f, 6.6f), 2.4f, 2.0f, 0, 0, true));
    s.shapes.push_back(ell(ShapeRole::Hill, K(-8.8f, 6.6f), 1.9f, 1.6f, 0, 270));
    s.shapes.push_back(ell(ShapeRole::Land, K(-13.3f, 11.0f), 1.2f, 1.2f, 0, 0, true));
    s.shapes.push_back(ell(ShapeRole::Hill, K(-13.3f, 11.0f), 1.0f, 1.0f, 0, 220));
    s.shapes.push_back(ell(ShapeRole::Land, K(-3.5f, 4.0f), 0.9f, 0.7f, 0, 0, true));
    s.shapes.push_back(ell(ShapeRole::Land, K(-4.4f, -6.6f), 1.8f, 1.4f, 0, 0, true));
    s.shapes.push_back(ell(ShapeRole::Hill, K(-4.4f, -6.6f), 1.4f, 1.1f, 0, 240));
    s.shapes.push_back(poly(ShapeRole::Land, pts({{-4.4f, -19.5f}, {-5.0f, -15.4f}, {-7.6f, -14.2f}, {-10.6f, -15.6f}, {-11.2f, -19.4f}, {-8.6f, -21.4f}}), 0, 0, true));
    s.shapes.push_back(ell(ShapeRole::Hill, K(-7.8f, -17.6f), 2.6f, 2.6f, 0, 420));
    s.fields.push_back(field(K(-7.8f, 9.6f), 70, 1100, true, -1));     // Eten
    s.fields.push_back(field(K(5.6f, 6.6f), 40, 1200, false));         // Moen
    s.fields.push_back(field(K(-3.5f, 4.0f), 0, 1000, false));         // Param
    s.detail.push_back(window(K(-7.5f, 9.5f), 4.5f));
    s.hasCamp = true; s.camp = K(-6.3f, 11.4f);
    s.hasBeach = true; s.beach = K(-7.9f, 12.2f); s.beachHeading = 0;
    a.infantry = 40; a.trucks = 6; a.tanks = 2; a.parked = 14; a.aa = true; a.field = "the Eten airfield";
    m.islands.push_back(a);
    m.anchored[int(Nation::IJN)] = {
        {ShipClass::Agano, "IJN Naka", K(-3.6f, 13.6f), deg(70)},
        {ShipClass::Agano, "IJN Katori", K(-2.4f, 12.0f), deg(70)},
        {ShipClass::Kagero, "IJN Maikaze", K(-4.4f, 15.1f), deg(70)},
        {ShipClass::Kagero, "IJN Fumizuki", K(-1.6f, 14.4f), deg(70)},
        {ShipClass::Kagero, "IJN Oite", K(-2.9f, 16.0f), deg(70)},
        {ShipClass::Kagero, "IJN Tachikaze", K(-10.6f, 9.4f), deg(70)},
    };
    m.anchorage[int(Nation::IJN)] = "the anchorage off Dublon";
    m.station[int(Nation::USN)] = K(50, 60);
    m.station[int(Nation::IJN)] = K(-30, -60);
    m.windFrom = deg(70); m.windKts = 10;
    m.surface[int(Nation::USN)] = K(22, 34);
    m.surface[int(Nation::IJN)] = K(-4, 13);
    m.half = 110000;
    return m;
}

// ---------------- the Philippines: Leyte Gulf, 20 October 1944 ----------------
MapDef leyte() {
    MapDef m{MapId::Philippines, "philippines", "Philippine Islands: Leyte Gulf", "20 October 1944",
             "The return to the Philippines. Leyte's east coast runs along the gulf: Tacloban and its airstrip on the "
             "Cataisan spit in the north, the landing beaches below it, rice and cane on the Leyte Valley, the central "
             "cordillera behind. Samar closes the gulf on the north, Homonhon guards its mouth."};
    MapIsland a;
    IslandSpec& s = a.spec;
    s.name = "Leyte"; s.owner = Nation::IJN; s.style = 3; s.center = K(-10, 0); s.half = 55000; s.cell = 200; s.rough = 0.8f;
    s.shapes.push_back(poly(ShapeRole::Land, pts({
        {46.0f, -58.0f}, {40.0f, -44.0f}, {33.0f, -37.0f}, {27.0f, -32.6f}, {25.4f, -29.2f}, {24.6f, -29.4f}, {23.2f, -30.8f}, {21.5f, -31.3f},
        {17.5f, -33.2f}, {12.3f, -31.5f}, {6.6f, -29.5f}, {-5.5f, -29.2f}, {-16.0f, -30.0f}, {-27.5f, -31.4f}, {-40.0f, -25.0f}, {-52.0f, -17.0f},
        {-66.0f, -10.5f}, {-72.0f, -14.0f}, {-72.0f, -58.0f}})));
    s.shapes.push_back(poly(ShapeRole::Land, pts({
        {48.0f, -30.0f}, {31.0f, -25.5f}, {27.5f, -22.0f}, {21.0f, -16.0f}, {12.2f, -9.8f}, {15.0f, 0.0f}, {12.2f, 9.8f}, {16.0f, 24.0f},
        {12.0f, 33.0f}, {3.3f, 45.9f}, {-7.7f, 54.0f}, {-2.0f, 57.5f}, {10.0f, 58.0f}, {48.0f, 58.0f}})));
    s.shapes.push_back(ell(ShapeRole::Land, K(-29.9f, 45.9f), 6.0f, 2.5f, 10));                             // Homonhon
    s.shapes.push_back(strip(ShapeRole::Hill, pts({{44.0f, -56.0f}, {12.0f, -51.0f}, {-28.0f, -46.0f}, {-60.0f, -32.0f}}), 12.0f, 950));
    s.shapes.push_back(strip(ShapeRole::Hill, pts({{42.0f, -16.0f}, {30.0f, 4.0f}, {26.0f, 28.0f}, {16.0f, 46.0f}}), 10.0f, 480));
    s.shapes.push_back(ell(ShapeRole::Hill, K(-29.9f, 45.9f), 4.0f, 1.6f, 10, 150));
    s.fields.push_back(field(K(25.4f, -30.0f), 20, 1300, true, -1));     // Tacloban, on the Cataisan spit
    s.fields.push_back(field(K(-4.8f, -31.2f), 0, 1300, false));         // Dulag
    s.detail.push_back(window(K(23, -31), 5.0f));
    s.hasBeach = true; s.beach = K(21.55f, -31.45f); s.beachHeading = deg(270);
    a.infantry = 64; a.trucks = 6; a.tanks = 3; a.parked = 10; a.aa = true; a.field = "the Tacloban airstrip";
    m.islands.push_back(a);
    m.station[int(Nation::USN)] = K(0, 95);
    m.station[int(Nation::IJN)] = K(110, 80);
    m.windFrom = deg(40); m.windKts = 9;
    m.invasion = 0; m.landers = "the Sixth Army";
    m.surface[int(Nation::IJN)] = K(-45, 18);
    m.surface[int(Nation::USN)] = K(-12, 4);
    m.half = 130000;
    return m;
}

MapDef pacific() {
    MapDef m{MapId::PacificOcean, "pacific", "Pacific Ocean", "1944",
             "Open ocean, no land for five hundred miles: two carrier task forces, the sea and the sky. As at the Coral Sea and "
             "in the Philippine Sea, the carriers fight without ever sighting each other."};
    m.station[int(Nation::USN)] = K(0, 0);
    m.station[int(Nation::IJN)] = bearing(300, 140);
    m.windFrom = 0; m.windKts = 8;
    m.surface[int(Nation::IJN)] = bearing(300, 75);
    m.surface[int(Nation::USN)] = bearing(300, 60);
    m.half = 160000;
    return m;
}

const std::vector<MapDef>& allMaps() {
    static const std::vector<MapDef> maps = [] {
        std::vector<MapDef> v;
        v.push_back(pacific()); v.push_back(leyte()); v.push_back(truk()); v.push_back(midway());
        v.push_back(pearl()); v.push_back(makin()); v.push_back(guadalcanal()); v.push_back(iwoJima());
        return v;
    }();
    return maps;
}

}  // namespace

const MapDef& mapDef(MapId id) {
    const auto& v = allMaps();
    return v[size_t(int(id) < int(MapId::COUNT) ? int(id) : 0)];
}
const char* mapKey(MapId id) { return mapDef(id).key; }
MapId mapFromKey(const char* key, bool* ok) {
    for (int i = 0; i < int(MapId::COUNT); ++i)
        if (key && std::string(key) == mapDef(MapId(i)).key) { if (ok) *ok = true; return MapId(i); }
    if (ok) *ok = false;
    return MapId::PacificOcean;
}

int enemyAirfieldIsland(const MapDef& m, Nation side) {
    for (size_t i = 0; i < m.islands.size(); ++i)
        if (m.islands[i].spec.owner != side && !m.islands[i].spec.fields.empty() && m.islands[i].spec.fields[0].main) return int(i);
    return -1;
}
int ownAirfieldIsland(const MapDef& m, Nation side) {
    for (size_t i = 0; i < m.islands.size(); ++i)
        if (m.islands[i].spec.owner == side && !m.islands[i].spec.fields.empty()) return int(i);
    return -1;
}
bool missionOnMap(MapId map, int t, Nation side) {
    const MapDef& m = mapDef(map);
    if (t == int(MissionType::AirfieldStrike)) return enemyAirfieldIsland(m, side) >= 0;
    if (t == int(MissionType::CloseSupport)) return m.invasion >= 0;
    return true;
}

void buildMap(World& w, MapId id, std::vector<int>& home, bool garrisons, uint64_t seed) {
    static std::mutex mu;
    static std::map<int, std::vector<std::vector<Island>>> cache;
    const MapDef& m = mapDef(id);
    std::vector<std::vector<Island>> grids;
    {
        std::lock_guard<std::mutex> lock(mu);
        auto it = cache.find(int(id));
        if (it == cache.end()) {
            std::vector<std::vector<Island>> g;
            for (size_t i = 0; i < m.islands.size(); ++i) g.push_back(generateShaped(m.islands[i].spec, 9001u + uint64_t(id) * 131u + i));
            it = cache.emplace(int(id), std::move(g)).first;
        }
        grids = it->second;
    }
    home.clear();
    for (auto& g : grids) home.push_back(w.addIslandGrids(std::move(g)));
    if (!garrisons) return;
    for (size_t i = 0; i < m.islands.size(); ++i) {
        const MapIsland& mi = m.islands[i];
        if (mi.infantry > 0 || mi.aa) w.garrison(home[i], seed + 11 + i, mi.infantry, mi.trucks, mi.tanks, mi.parked, mi.aa);
    }
}

}  // namespace pac
