#pragma once
// The scenario editor: a chart of the map with the scenario's forces on it, a palette of things to place and a panel
// of the selected thing's properties. Engine-free: the front end feeds it input each frame and draws what it asks for
// (a list of rectangles, lines, discs, triangles, text and the chart image), so Godot and Foundry share all of it.
//
// Screen: the chart in the middle (north up), the palette on the left, the properties on the right.
//   mouse: left click selects or places, left drag moves (or pans the empty sea), right or middle drag pans, wheel zooms
//   keys:  1-8 tools, Esc back to selecting, Q/E turn, Delete removes, Up/Down/Left/Right/Enter work the panel,
//          Ctrl+S save, Ctrl+Z undo, Ctrl+D duplicate, F5 fly it, F fit the map, X side for new things
#include "Scenario.hpp"
#include "World.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fd {

enum class EdKey : uint8_t { Up, Down, Left, Right, Enter, Escape, Backspace, Delete, Tab, F5, PageUp, PageDown, S, Z, D, N, COUNT };

struct EditorInput {
    float mx = 0, my = 0, wheel = 0;          // pointer (pixels), wheel notches (+: away from the user)
    bool left = false, right = false, middle = false;   // held
    bool ctrl = false, shift = false;
    std::vector<EdKey> keys;                  // pressed this frame (key repeat included)
    std::u32string text;                      // characters typed this frame
};

// A packed colour: 0xRRGGBBAA.
constexpr uint32_t edColor(int r, int g, int b, int a = 255) {
    return (uint32_t(r) << 24) | (uint32_t(g) << 16) | (uint32_t(b) << 8) | uint32_t(a);
}

struct DrawCmd {
    enum Kind : uint8_t { Rect, RectLine, Line, Disc, Ring, Tri, Text, Image };
    Kind kind = Rect;
    // Rect, RectLine, Image: x, y, w, h.  Line: (x, y) to (w, h).  Disc, Ring: centre (x, y), radius w.
    // Tri: (x, y), (w, h), (x2, y2).  Text: top-left (x, y), size h.
    float x = 0, y = 0, w = 0, h = 0, x2 = 0, y2 = 0;
    float width = 1;                          // Line, RectLine, Ring: thickness
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;     // Image: the part of the image to draw (0..1)
    uint32_t rgba = 0xffffffffu;
    int image = 0;                            // Image: which (see Editor::image)
    std::string text;
};

// An RGBA8 image the editor draws; `version` changes when the pixels do (upload it again then).
struct EdImage {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    uint32_t version = 0;
};

// A scenario on disk (or a built-in example) for the menu's list.
struct ScenarioEntry {
    pac::Scenario sc;
    std::string path;          // "" for the examples
    bool example = false;
    bool ok = true;            // false: the file would not load (sc.description says why)
};
std::string scenarioDir();     // %APPDATA%\FlightDeck\scenarios, or ~/.local/share/FlightDeck/scenarios
std::vector<ScenarioEntry> listScenarios();
// A free file name in scenarioDir() for a scenario called `name`.
std::string scenarioPathFor(const std::string& name);

class Editor {
public:
    Editor();
    void open(const pac::Scenario& sc, const std::string& path);   // path "": not saved yet
    void update(const EditorInput& in, float dt, float screenW, float screenH);
    const std::vector<DrawCmd>& draw() const { return cmds_; }
    const EdImage& image(int i) const { return images_[i & 1]; }

    std::function<float(const std::string&, float)> measure;   // the front end's text width (pixels) at a size

    // Requests to the front end, which acts on them and clears them.
    bool wantPlay = false;     // fly the scenario as it stands (scenario())
    bool wantExit = false;     // back to the menu

    const pac::Scenario& scenario() const { return sc_; }
    const std::string& path() const { return path_; }
    bool dirty() const { return dirty_; }
    void note(const std::string& s) { msg_ = s; msgTime_ = 5; }
    bool save();               // Ctrl+S: to path(), or a new file named after the scenario

    // Panel rows (public for the tests): what the panel shows for the current selection.
    struct Row {
        std::string label, value;
        enum Kind : uint8_t { Value, Text, Action, Header } kind = Value;
        std::function<void(int)> step;                       // Value: -1 / +1
        std::function<std::string()> get;                    // Text
        std::function<void(const std::string&)> set;         // Text
        std::function<void()> act;                           // Action
        size_t maxLen = 60;
    };
    std::vector<Row> rows();
    int selected() const { return sel_; }
    void select(int i) { sel_ = i; rowSel_ = 0; }
    // Places a new thing of `tool` (1..7, as the palette) at world x/z, as a click with that tool would.
    int place(int tool, float x, float z);

private:
    struct Hit { int item = -1; int what = 0; };   // what: 0 the thing, 1 its target, 2 the player's start
    float sx(float z) const { return mapCx_ + (z - viewZ_) * scale_; }
    float sy(float x) const { return mapCy_ - (x - viewX_) * scale_; }
    float wx(float py) const { return viewX_ - (py - mapCy_) / scale_; }
    float wz(float px) const { return viewZ_ + (px - mapCx_) / scale_; }
    float textW(const std::string& s, float size) const;
    void touch();              // about to change the scenario: keep an undo copy, mark it unsaved
    void undo();
    void fit();
    void rebuildTerrain();
    void renderChart(EdImage& img, int w, int h, float xTop, float zLeft, float mpp);
    Hit hitTest(float px, float py) const;
    void keys(const EditorInput& in);
    void mouse(const EditorInput& in, float dt);
    void layout();
    void drawAll();
    void drawChart();
    void drawItems();
    void drawPalette();
    void drawPanel();
    void drawBars();
    void deleteSelected();
    void duplicateSelected();
    void rotateSelected(float rad);
    void finishText(bool keep);

    // draw-list helpers
    void rect(float x, float y, float w, float h, uint32_t c);
    void rectLine(float x, float y, float w, float h, float t, uint32_t c);
    void line(float x0, float y0, float x1, float y1, float t, uint32_t c);
    void disc(float x, float y, float r, uint32_t c);
    void ring(float x, float y, float r, float t, uint32_t c);
    void tri(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c);
    void text(const std::string& s, float x, float y, float size, uint32_t c);
    void shadow(const std::string& s, float x, float y, float size, uint32_t c);

    pac::Scenario sc_;
    std::string path_;
    bool dirty_ = false, exitArmed_ = false;
    std::vector<pac::Scenario> undo_;
    pac::World world_;         // the chart's islands (no units)
    bool terrainDirty_ = true;

    // view
    float W_ = 1280, H_ = 720;
    float mapX0_ = 0, mapY0_ = 0, mapX1_ = 0, mapY1_ = 0, mapCx_ = 0, mapCy_ = 0;
    float viewX_ = 0, viewZ_ = 0, scale_ = 0.005f;   // world centre of the chart, pixels per metre
    bool fitted_ = false;
    EdImage images_[2];        // 0: the whole map, 1: a sharper view of where the chart is zoomed in
    float img1X_ = 0, img1Z_ = 0, img1Mpp_ = 0; int img1W_ = 0, img1H_ = 0;
    float img0Half_ = 0;
    float settle_ = 0;         // seconds the view has been still
    bool img1Valid_ = false;

    // interaction
    int tool_ = 0;             // 0 select, 1..7 ScKind+1, 8 the player's start
    pac::Nation newSide_ = pac::Nation::USN;
    int sel_ = -1;             // selected item (-1: the scenario itself)
    int rowSel_ = 0, rowScroll_ = 0;
    Hit drag_{};
    bool dragging_ = false, panning_ = false, moved_ = false, dirtyBefore_ = false, startSel_ = false;
    float pressX_ = 0, pressY_ = 0, lastX_ = 0, lastY_ = 0;
    bool prevLeft_ = false, prevRight_ = false, prevMiddle_ = false;
    float mx_ = 0, my_ = 0;
    bool editing_ = false; std::string editBuf_; int editRow_ = -1; float caret_ = 0;
    std::string msg_; float msgTime_ = 0;
    float time_ = 0;
    std::vector<DrawCmd> cmds_;
};

}  // namespace fd
