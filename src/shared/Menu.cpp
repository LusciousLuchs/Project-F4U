#include "GameState.hpp"

#include <algorithm>

namespace fd {

using namespace pac;

bool missionOffered(const Game& g, int mission) {
    return missionOnMap(MapId(g.mapSel), mission, g.side == 0 ? Nation::USN : Nation::IJN);
}

MenuAct menuInput(Game& g, const MenuKeys& k) {
    switch (g.menuStep) {
    case 0: {
        if (k.up) g.topSel = (g.topSel + 3) % 4;
        if (k.down) g.topSel = (g.topSel + 1) % 4;
        if ((k.up || k.down) && g.topSel < 2 && g.side != g.topSel) {
            g.side = g.topSel;
            const std::vector<int> l = sideAircraft(g.side);
            if (!l.empty()) g.acSel = l.front();
        }
        if (k.next) {
            if (g.topSel < 2) g.menuStep = 1;
            else if (g.topSel == 2) { g.customs = listScenarios(); g.customSel = std::clamp(g.customSel, 0, std::max(0, int(g.customs.size()) - 1)); g.menuStep = 4; }
            else return MenuAct::NewScenario;
        } else if (k.quit) return MenuAct::Quit;
        break;
    }
    case 1: {
        const std::vector<int> mine = sideAircraft(g.side);
        int i = 0;
        for (size_t q = 0; q < mine.size(); ++q) if (mine[q] == g.acSel) i = int(q);
        const int n = int(mine.size());
        if (k.down) g.acSel = mine[size_t((i + 1) % n)];
        if (k.up) g.acSel = mine[size_t((i + n - 1) % n)];
        if (k.next) g.menuStep = 2;
        else if (k.back) g.menuStep = 0;
        break;
    }
    case 2: {
        const int n = int(MapId::COUNT);
        if (k.down) g.mapSel = (g.mapSel + 1) % n;
        if (k.up) g.mapSel = (g.mapSel + n - 1) % n;
        if (k.next) {
            g.menuStep = 3;
            if (!missionOffered(g, g.sel)) g.sel = 0;
        } else if (k.back) g.menuStep = 1;
        break;
    }
    case 3: {
        const int n = int(MissionType::COUNT);
        if (k.down || k.up) {
            for (int s = 1; s <= n; ++s) {
                const int c = (g.sel + (k.down ? s : n - s)) % n;
                if (missionOffered(g, c)) { g.sel = c; break; }
            }
        }
        if (k.fly) return MenuAct::Fly;
        if (k.flyAuto) return MenuAct::FlyAuto;
        if (k.back) g.menuStep = 2;
        break;
    }
    default: {
        const int n = int(g.customs.size());
        if (n > 0 && k.down) g.customSel = (g.customSel + 1) % n;
        if (n > 0 && k.up) g.customSel = (g.customSel + n - 1) % n;
        if (k.newOne) return MenuAct::NewScenario;
        if (n > 0 && k.edit) return MenuAct::EditCustom;
        if (n > 0 && k.fly && g.customs[size_t(g.customSel)].ok) return MenuAct::PlayCustom;
        if (k.back) g.menuStep = 0;
        break;
    }
    }
    return MenuAct::None;
}

}  // namespace fd
