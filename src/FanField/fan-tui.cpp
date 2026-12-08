#include "fan-api.h"
#include "fan-terminal.h"
#include <cmath>
#include <iomanip>
#include <sstream>

namespace {
using namespace fanfield;
using namespace fanfield::ui;

std::string lower(std::string text) {
    for (char& ch : text) if (static_cast<unsigned char>(ch) < 128) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return text;
}
std::string fixed(double value, int digits = 1) {
    std::ostringstream output; output << std::fixed << std::setprecision(digits) << value; return output.str();
}
std::string pathLabel(std::string text, int width) {
    if (cells(text) <= width) return text;
    while (!text.empty() && cells(text) > width - 3) text.erase(0, glyphs(text).front().text.size());
    return "..." + text;
}
std::vector<std::string> wrapped(const std::string& value, int width) {
    std::vector<std::string> result;
    std::string line;
    for (const auto& glyph : glyphs(value)) {
        if (cells(line) + glyph.width > width) { result.push_back(line); line.clear(); }
        line += glyph.text;
    }
    if (!line.empty()) result.push_back(line);
    return result;
}
struct App {
    enum class Mode { Browse, Search, Files, InputPath, OutputPath, Help };
    std::string input, output, contents, query, draft, folder, status = "F2 / O: open a Portal file to begin.";
    Json::Value document, result;
    std::vector<int> matches;
    std::vector<files::Entry> entries;
    int cursor = 0, scroll = 0, anchor = -1, startId = -1, view = 0, page = 0, fileCursor = 0, fileScroll = 0;
    bool error = false, outputExplicit = false, running = true;
    Mode mode = Mode::Browse;

    void message(const std::string& text, bool failed = false) { status = text; error = failed; }
    bool loaded() const { return document["portals"].isArray() && !document["portals"].empty(); }
    bool ready() const { return result["plan"].isObject(); }
    void filter() {
        matches.clear();
        const std::string needle = lower(query);
        for (Json::ArrayIndex i = 0; i < document["portals"].size(); ++i) {
            const auto& portal = document["portals"][i];
            const std::string haystack = std::to_string(portal["id"].asInt()) + " " + portal["name"].asString() + " " + portal["latlng"].asString();
            if (lower(haystack).find(needle) != std::string::npos) matches.push_back(static_cast<int>(i));
        }
        cursor = 0; scroll = 0;
    }
    void load(const std::string& path) {
        mode = Mode::Browse;
        document = Json::Value(); result = Json::Value(); anchor = -1; startId = -1; query.clear(); matches.clear();
        try {
            input = files::absolute(path);
            contents = files::read(input);
            document = fanfield::inspect(input);
            if (!outputExplicit) output = files::join(files::parent(input), "fan-output");
            filter();
            const int suggested = document["suggestedAnchorId"].asInt();
            for (std::size_t i = 0; i < matches.size(); ++i) if (document["portals"][matches[i]]["id"].asInt() == suggested) cursor = static_cast<int>(i);
            message("Loaded " + std::to_string(document["portals"].size()) + " Portals. Enter: set anchor and preview; F6: export.");
        } catch (const std::exception& failure) { message(failure.what(), true); }
    }
    void preview() {
        result = Json::Value(); page = 0;
        try {
            if (!loaded()) throw std::runtime_error("Open a Portal file with F2 first.");
            if (anchor < 0) throw std::runtime_error("Highlight a Portal and press Enter to choose the anchor.");
            if (files::read(input) != contents) throw std::runtime_error("Input changed on disk. Reopen it with F2 before planning.");
            result = fanfield::preview(input, anchor, startId);
            message("Preview ready. Tab: map / links / keys / route. F6 / G: export all seven files.");
        } catch (const std::exception& failure) { message(failure.what(), true); }
    }
    void chooseAnchor() {
        if (matches.empty()) { message("No matching Portal. Esc clears the filter.", true); return; }
        anchor = document["portals"][matches[cursor]]["id"].asInt();
        preview();
    }
    void exportFiles() {
        if (!ready()) { preview(); if (!ready()) return; }
        try {
            if (files::read(input) != contents) throw std::runtime_error("Input changed on disk. Reopen it with F2 before exporting.");
            const std::string target = files::join(files::absolute(output), "fan-result.txt");
            if (
#ifdef _WIN32
                lower(files::absolute(input)) == lower(target)
#else
                files::absolute(input) == target
#endif
            ) throw std::runtime_error("Choose a different output directory; the report would overwrite your input.");
            files::makeDirectories(files::absolute(output));
            fanfield::exportPlan(result, target);
            message("EXPORTED 7 files: " + files::absolute(output) + " | Overlay assignments + walking route.");
        } catch (const std::exception& failure) { message(failure.what(), true); }
    }
    void browse(const std::string& directory) {
        try {
            folder = files::absolute(directory);
            entries = files::list(folder);
            const std::string ancestor = files::parent(folder);
            if (ancestor != folder) entries.insert(entries.begin(), {"..", ancestor, true});
            fileCursor = 0; fileScroll = 0;
            for (std::size_t i = 0; i < entries.size(); ++i) if (entries[i].path == input) fileCursor = static_cast<int>(i);
            mode = Mode::Files;
        } catch (const std::exception& failure) { mode = Mode::Browse; message(failure.what(), true); }
    }
    void openFiles() { browse(input.empty() || !files::directory(files::parent(input)) ? files::absolute(".") : files::parent(input)); }
    void move(int delta) { if (!matches.empty()) cursor = std::max(0, std::min(static_cast<int>(matches.size()) - 1, cursor + delta)); }
    void handle(const Key& key, int height) {
        if (key.kind == KeyKind::Quit) { running = false; return; }
        if (key.kind == KeyKind::None || key.kind == KeyKind::Resize) return;
        const std::string character = lower(key.text);
        if (mode == Mode::Help) { if (key.kind == KeyKind::Escape || key.kind == KeyKind::Enter || key.kind == KeyKind::F1 || character == "q") mode = Mode::Browse; return; }
        if (mode == Mode::InputPath || mode == Mode::OutputPath) {
            if (key.kind == KeyKind::Escape) { mode = Mode::Browse; return; }
            if (key.kind == KeyKind::Clear) draft.clear();
            else if (key.kind == KeyKind::Backspace) popCharacter(draft);
            else if (key.kind == KeyKind::Character) draft += key.text;
            else if (key.kind == KeyKind::Enter) {
                try {
                    std::string path = draft;
                    if (path.size() >= 2 && path.front() == '"' && path.back() == '"') path = path.substr(1, path.size() - 2);
                    if (path.empty()) throw std::runtime_error("Path is empty.");
                    if (mode == Mode::InputPath) { if (files::directory(path)) browse(path); else load(path); }
                    else { output = files::absolute(path); outputExplicit = true; mode = Mode::Browse; message("Output directory set. F6 exports the preview here."); }
                } catch (const std::exception& failure) { message(failure.what(), true); }
            }
            return;
        }
        if (mode == Mode::Files) {
            const int last = std::max(0, static_cast<int>(entries.size()) - 1);
            if (key.kind == KeyKind::Escape) mode = Mode::Browse;
            else if (key.kind == KeyKind::Backspace || key.kind == KeyKind::Left) browse(files::parent(folder));
            else if (key.kind == KeyKind::Up || character == "k") fileCursor = std::max(0, fileCursor - 1);
            else if (key.kind == KeyKind::Down || character == "j") fileCursor = std::min(last, fileCursor + 1);
            else if (key.kind == KeyKind::Home) fileCursor = 0;
            else if (key.kind == KeyKind::End) fileCursor = last;
            else if (key.kind == KeyKind::PageUp) fileCursor = std::max(0, fileCursor - std::max(1, height - 12));
            else if (key.kind == KeyKind::PageDown) fileCursor = std::min(last, fileCursor + std::max(1, height - 12));
            else if (character == "p") { draft = input.empty() ? folder : input; mode = Mode::InputPath; }
            else if (key.kind == KeyKind::Enter && !entries.empty()) {
                const auto entry = entries[fileCursor];
                if (entry.directory) browse(entry.path); else load(entry.path);
            }
            return;
        }
        if (mode == Mode::Search) {
            if (key.kind == KeyKind::Escape) { query.clear(); filter(); mode = Mode::Browse; }
            else if (key.kind == KeyKind::Enter) { mode = Mode::Browse; chooseAnchor(); }
            else if (key.kind == KeyKind::Up) move(-1);
            else if (key.kind == KeyKind::Down) move(1);
            else if (key.kind == KeyKind::Backspace) { popCharacter(query); filter(); }
            else if (key.kind == KeyKind::Clear) { query.clear(); filter(); }
            else if (key.kind == KeyKind::Character) { query += key.text; filter(); }
            return;
        }
        if (character == "q") running = false;
        else if (key.kind == KeyKind::F1 || character == "h" || character == "?") mode = Mode::Help;
        else if (key.kind == KeyKind::F2 || character == "o") openFiles();
        else if (key.kind == KeyKind::F3 || character == "d") { draft = output; mode = Mode::OutputPath; }
        else if (character == "/") mode = Mode::Search;
        else if (character == "s" && !matches.empty()) {startId=document["portals"][matches[cursor]]["id"].asInt();if(anchor>=0) preview();else message("Walking start set to #"+std::to_string(startId));}
        else if (character == "x") {startId=-1;if(anchor>=0) preview();else message("Walking start is free.");}
        else if (key.kind == KeyKind::Escape) { query.clear(); filter(); }
        else if (key.kind == KeyKind::Up || character == "k") move(-1);
        else if (key.kind == KeyKind::Down || character == "j") move(1);
        else if (key.kind == KeyKind::Home) cursor = 0;
        else if (key.kind == KeyKind::End && !matches.empty()) cursor = static_cast<int>(matches.size()) - 1;
        else if (key.kind == KeyKind::PageUp) move(-std::max(1, height - 13));
        else if (key.kind == KeyKind::PageDown) move(std::max(1, height - 13));
        else if (key.kind == KeyKind::Enter) chooseAnchor();
        else if (key.kind == KeyKind::F5 || character == "r") { if (anchor < 0) chooseAnchor(); else preview(); }
        else if (key.kind == KeyKind::F6 || character == "g") exportFiles();
        else if (key.kind == KeyKind::Tab) { view = (view + 1) % 4; page = 0; }
        else if (character == "]") ++page;
        else if (character == "[") page = std::max(0, page - 1);
    }
};

void line(Screen& screen, int x0, int y0, int x1, int y1, const char* glyph, Style style) {
    const int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    const int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int error = dx + dy;
    while (true) {
        screen.text(x0, y0, glyph, style, 1);
        if (x0 == x1 && y0 == y1) break;
        const int twice = 2 * error;
        if (twice >= dy) { error += dy; x0 += sx; }
        if (twice <= dx) { error += dx; y0 += sy; }
    }
}
void map(Screen& screen, const App& app, int x, int y, int width, int height) {
    if (!app.loaded() || width < 4 || height < 3) return;
    const Json::Value* center = &app.document["portals"][0];
    for (const auto& portal : app.document["portals"]) if (portal["id"].asInt() == app.anchor) center = &portal;
    const double pi = std::acos(-1.0), lat0 = (*center)["lat"].asDouble() * pi / 180, lng0 = (*center)["lng"].asDouble() * pi / 180;
    const auto project = [&](double latitude, double longitude) {
        const double lat = latitude * pi / 180, delta = longitude * pi / 180 - lng0;
        const double denominator = std::sin(lat0) * std::sin(lat) + std::cos(lat0) * std::cos(lat) * std::cos(delta);
        const double safe = std::max(1e-8, denominator);
        return std::make_pair(std::cos(lat) * std::sin(delta) / safe,
                             (std::cos(lat0) * std::sin(lat) - std::sin(lat0) * std::cos(lat) * std::cos(delta)) / safe);
    };
    std::vector<std::pair<double, double>> points;
    double minX = 0, minY = 0, maxX = 0, maxY = 0;
    for (const auto& portal : app.document["portals"]) {
        const auto point = project(portal["lat"].asDouble(), portal["lng"].asDouble());
        points.push_back(point); minX = std::min(minX, point.first); maxX = std::max(maxX, point.first);
        minY = std::min(minY, point.second); maxY = std::max(maxY, point.second);
    }
    const double scale = std::min((width - 3) / std::max(1e-8, maxX - minX), (height - 2) * 2.0 / std::max(1e-8, maxY - minY));
    const auto pixel = [&](const std::pair<double, double>& point) {
        return std::make_pair(x + 1 + static_cast<int>(std::round((point.first - (minX + maxX) / 2) * scale + (width - 3) / 2.0)),
                             y + static_cast<int>(std::round(((maxY + minY) / 2 - point.second) * scale / 2 + (height - 2) / 2.0)));
    };
    for (const auto& edge : app.result["drawtools"]) {
        const auto& a = edge["latLngs"][0]; const auto& b = edge["latLngs"][1];
        const auto from = pixel(project(a["lat"].asDouble(), a["lng"].asDouble()));
        const auto to = pixel(project(b["lat"].asDouble(), b["lng"].asDouble()));
        const bool existing = edge["color"].asString() == "#FF9900";
        line(screen, from.first, from.second, to.first, to.second, existing ? ":" : ".", Style(existing ? 214 : 38));
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto point = pixel(points[i]);
        const bool anchor = app.document["portals"][static_cast<int>(i)]["id"].asInt() == app.anchor;
        screen.text(point.first, point.second, anchor ? "A" : "o", Style(anchor ? 214 : 159, 234, true), 1);
        if (points.size() <= 20) screen.text(point.first + 1, point.second, std::to_string(app.document["portals"][static_cast<int>(i)]["id"].asInt()), Style(250), 3);
    }
    screen.text(x + width - 3, y, "N^", Style(244), 2);
}

Screen render(App& app, int width, int height) {
    Screen screen(width, height);
    const Style header(231, 23, true), muted(244), accent(117, 234, true);
    screen.fill(0, 0, width, header); screen.text(2, 0, "INGRESS FIELD DESIGN  /  FAN PLANNER", header, width - 4);
    if (width < 80 || height < 24) {
        screen.text(2, 3, "Resize terminal to at least 80 x 24.", accent, width - 4);
        screen.text(2, 5, "Q or Ctrl+C: quit", muted, width - 4); return screen;
    }
    screen.text(2, 2, "INPUT ", accent); screen.text(9, 2, pathLabel(app.input.empty() ? "F2 / O: browse for maxfield-portals.txt" : app.input, width - 11), Style(), width - 11);
    screen.text(2, 3, "OUTPUT", accent); screen.text(9, 3, pathLabel(app.output, width - 11), Style(250), width - 11);
    const int left = std::max(36, std::min(65, width / 2)), right = width - left - 3, rows = height - 13;
    screen.box(1, 5, left, height - 9, "PORTALS " + std::to_string(app.matches.size()) + "/" + std::to_string(app.document["portals"].size()));
    screen.text(3, 6, "/ " + app.query + (app.mode == App::Mode::Search ? "_" : ""), Style(app.mode == App::Mode::Search ? 231 : 244), left - 4);
    screen.fill(2, 7, left - 2, Style(250, 238, true));
    screen.text(3, 7, "  ID   NAME", Style(250, 238, true));
    screen.text(left - 13, 7, "KEYS SBUL", Style(250, 238, true), 11);
    if (app.cursor < app.scroll) app.scroll = app.cursor;
    if (app.cursor >= app.scroll + rows) app.scroll = app.cursor - rows + 1;
    for (int row = 0; row < rows && row + app.scroll < static_cast<int>(app.matches.size()); ++row) {
        const int index = row + app.scroll;
        const auto& portal = app.document["portals"][app.matches[index]];
        const bool chosen = portal["id"].asInt() == app.anchor;
        const Style style(chosen ? 214 : 252, index == app.cursor ? 24 : 234, index == app.cursor || chosen);
        screen.fill(2, 8 + row, left - 2, style);
        std::ostringstream id; id << (chosen ? "A" : " ") << std::setw(4) << portal["id"].asInt();
        screen.text(3, 8 + row, id.str(), style, 6);
        screen.text(10, 8 + row, portal["name"].asString(), style, left - 24);
        screen.text(left - 13, 8 + row, std::to_string(portal["keys"].asInt()), style, 5);
        screen.text(left - 7, 8 + row, portal["sbul"].asBool() ? "yes" : "-", style, 3);
    }
    if (app.matches.empty()) screen.text(3, 9, app.loaded() ? "No matches. Esc clears the filter." : "Open a Portal file with F2 / O.", muted, left - 4);
    const int rx = left + 2;
    screen.box(rx, 5, right, 8, "PLAN SUMMARY");
    const Json::Value& plan = static_cast<const Json::Value&>(app.result)["plan"];
    std::string anchorName = "none - Enter chooses highlighted Portal";
    for (const auto& portal : app.document["portals"]) if (portal["id"].asInt() == app.anchor) anchorName = "#" + std::to_string(app.anchor) + " " + portal["name"].asString();
    screen.text(rx + 2, 6, "Anchor " + anchorName, Style(214), right - 4);
    if (!plan.isNull()) {
        screen.text(rx + 2, 7, "Fields " + std::to_string(plan["newFieldCount"].asInt()) + " new / " + std::to_string(plan["fieldCount"].asInt()) + " total", Style(159), right - 4);
        screen.text(rx + 2, 8, "Links  " + std::to_string(plan["linkCount"].asInt()) + " new / " + std::to_string(plan["existingLinkCount"].asInt()) + " retained", Style(), right - 4);
        int farm = 0; for (const auto& portal : plan["portals"]) farm += portal["keysToFarm"].asInt();
        screen.text(rx + 2, 9, "Keys   " + std::to_string(plan["linkCount"].asInt()) + " needed / " + std::to_string(farm) + " to farm", Style(farm ? 214 : 159), right - 4);
        screen.text(rx + 2, 10, "AP " + std::to_string(plan["ap"].asInt64()) + " / " + std::to_string(plan["apUpperBound"].asInt64()) + (plan["optimal"].asBool() ? " OPTIMAL" : " BEST FOUND"), accent, right - 4);
        screen.text(rx + 2, 11, "Walk " + fixed(plan["walkingRoute"]["distanceKm"].asDouble(),2) + " km | start " + (app.startId<0 ? "free" : "#"+std::to_string(app.startId)), accent, right - 4);
    } else {
        screen.text(rx + 2, 8, "Enter: anchor + preview", accent, right - 4);
        screen.text(rx + 2, 9, "Preview does not write files.", muted, right - 4);
        screen.text(rx + 2, 10, "Retained links: " + std::to_string(app.document["existingLinkCount"].asInt()), muted, right - 4);
    }
    const int top = 13, bodyHeight = height - 17;
    screen.box(rx, top, right, bodyHeight, app.view == 0 ? "MAP  [Tab: LINKS / KEYS]" : app.view == 1 ? "LINKS  [Tab: KEYS]" : app.view == 2 ? "KEYS  [Tab: ROUTE]" : "WALKING ROUTE  [Tab: MAP]");
    if (app.view == 0) {
        if (app.error && !app.ready()) {
            const auto detail = wrapped(app.status, right - 4);
            for (std::size_t i = 0; i < detail.size() && static_cast<int>(i) < bodyHeight - 3; ++i) screen.text(rx + 2, top + 1 + static_cast<int>(i), detail[i], Style(217), right - 4);
        } else map(screen, app, rx + 1, top + 1, right - 2, bodyHeight - 3);
        screen.text(rx + 2, top + bodyHeight - 2, "A anchor  . new  : retained", muted, right - 4);
    } else if (plan.isNull()) {
        screen.text(rx + 2, top + 2, "Choose an anchor to preview results.", muted, right - 4);
    } else {
        const int count = std::max(1, bodyHeight - 4);
        const auto& records = app.view == 1 ? plan["steps"] : app.view == 2 ? plan["portals"] : plan["walkingRoute"]["visits"];
        app.page = std::max(0, std::min(app.page, std::max(0, (static_cast<int>(records.size()) - 1) / count)));
        screen.text(rx + 2, top + 1, app.view == 1 ? "STEP   FROM -> TO" : app.view == 2 ? "ID   NEED / HAVE / FARM" : "VISIT  PORTAL  FARM  DISTANCE", accent, right - 4);
        for (int i = 0; i < count && app.page * count + i < static_cast<int>(records.size()); ++i) {
            const auto& record = records[app.page * count + i];
            std::string text;
            if (app.view == 1) {
                std::string from, to;
                for (const auto& portal : plan["portals"]) {
                    if (portal["ref"] == record["from"]) from = "#" + std::to_string(portal["number"].asInt());
                    if (portal["ref"] == record["to"]) to = "#" + std::to_string(portal["number"].asInt()) + " " + portal["name"].asString();
                }
                text = std::to_string(record["step"].asInt()) + "  " + from + " -> " + to;
            } else if (app.view == 3) text = std::to_string(record["visit"].asInt()) + "  #" + std::to_string(record["portalNumber"].asInt()) + "  farm " + std::to_string(record["keysToFarm"].asInt()) + "  " + fixed(record["cumulativeKm"].asDouble(), 2) + " km  " + record["name"].asString();
            else text = "#" + std::to_string(record["number"].asInt()) + "  " + std::to_string(record["keysRequired"].asInt()) + " / " + std::to_string(record["keysAvailable"].asInt()) + " / " + std::to_string(record["keysToFarm"].asInt()) + "  " + record["name"].asString();
            screen.text(rx + 2, top + 2 + i, text, Style(), right - 4);
        }
        screen.text(rx + 2, top + bodyHeight - 2, "[ / ] page  " + std::to_string(app.page + 1), muted, right - 4);
    }
    screen.fill(0, height - 3, width, Style(app.error ? 217 : 157, app.error ? 52 : 22));
    screen.text(1, height - 3, (app.error ? "ERROR: " : "") + app.status, Style(app.error ? 217 : 157, app.error ? 52 : 22), width - 2);
    screen.text(1, height - 2, "F2/O Open  F3/D Output  / Filter  Enter Anchor  F5/R Preview  F6/G Export", Style(250), width - 2);
    screen.text(1, height - 1, "Arrows/J/K Move  Tab View  S Start  X Free  [/] Page  F1 Help  Q Quit", muted, width - 2);
    if (app.mode == App::Mode::Files || app.mode == App::Mode::InputPath || app.mode == App::Mode::OutputPath || app.mode == App::Mode::Help) {
        const int w = std::min(width - 8, 100), h = app.mode == App::Mode::Files ? height - 8 : app.mode == App::Mode::Help ? 20 : 9;
        const int x = (width - w) / 2, y = (height - h) / 2;
        for (int row = y; row < y + h; ++row) screen.fill(x, row, w, Style());
        screen.box(x, y, w, h, app.mode == App::Mode::Files ? "OPEN PORTAL FILE" : app.mode == App::Mode::Help ? "KEYBOARD HELP" : app.mode == App::Mode::InputPath ? "INPUT FILE / DIRECTORY" : "OUTPUT DIRECTORY");
        if (app.mode == App::Mode::Files) {
            screen.text(x + 2, y + 1, app.folder, accent, w - 4);
            const int count = h - 5;
            if (app.fileCursor < app.fileScroll) app.fileScroll = app.fileCursor;
            if (app.fileCursor >= app.fileScroll + count) app.fileScroll = app.fileCursor - count + 1;
            for (int row = 0; row < count && app.fileScroll + row < static_cast<int>(app.entries.size()); ++row) {
                const int i = app.fileScroll + row;
                const auto& entry = app.entries[i];
                const Style style(entry.directory ? 117 : 252, i == app.fileCursor ? 24 : 234, i == app.fileCursor);
                screen.fill(x + 1, y + 2 + row, w - 2, style);
                screen.text(x + 2, y + 2 + row, (entry.directory ? "[DIR] " : "      ") + entry.name, style, w - 4);
            }
            screen.text(x + 2, y + h - 2, "Enter open | Backspace parent | P type path | Esc cancel", muted, w - 4);
        } else if (app.mode == App::Mode::Help) {
            const std::vector<std::string> help = {
                "F2 / O       Browse for Exporter TXT or Bookmarks JSON",
                "F3 / D       Set output directory (created on export)",
                "/            Search Portal name, ID or coordinates",
                "Enter        Set highlighted Portal as anchor + preview",
                "F5 / R       Refresh preview; no files written",
                "F6 / G       Export report, Overlay files and walking route",
                "Tab          Switch map, links, keys and walking route",
                "S / X        Set highlighted walking start / free start",
                "[ / ]        Page the links, keys or route view",
                "Esc          Clear filter / close dialog",
                "Ctrl+U       Clear a path or search input",
                "Q / Ctrl+C   Exit and restore the terminal",
                "",
                "Output files in the chosen directory are replaced on export.",
                "Map is schematic. Check real Intel blockers before linking."
            };
            for (std::size_t i = 0; i < help.size(); ++i) screen.text(x + 2, y + 2 + static_cast<int>(i), help[i], Style(), w - 4);
        } else {
            std::string text = app.draft;
            while (cells(text) > w - 6 && !text.empty()) { const auto first = glyphs(text).front(); text.erase(0, first.text.size()); }
            screen.text(x + 2, y + 2, text + "_", Style(231, 24), w - 4);
            screen.text(x + 2, y + 4, "Enter apply | Ctrl+U clear | Backspace edit | Esc cancel", muted, w - 4);
            if (app.error) screen.text(x + 2, y + 6, app.status, Style(217), w - 4);
        }
    }
    return screen;
}

#ifndef FANFIELD_TUI_NO_MAIN
void usage() {
    std::cout << "Usage: fan-tui [--input FILE] [--output-dir DIRECTORY] [--anchor-id N]\n"
                 "Keyboard: F2/O open, arrows select, Enter anchor, F3/D output, F6/G export.\n"
                 "Tab switches map/links/keys. F1 help. Q or Ctrl+C exits.\n"
                 "Diagnostics: --snapshot FILE [--width 120 --height 32] [--view map|links|keys] [--query TEXT]\n";
}
int number(const std::string& text) {
    if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos) throw std::runtime_error("Expected a non-negative integer.");
    return std::stoi(text);
}
#endif
} // namespace

#ifndef FANFIELD_TUI_NO_MAIN
int main(int argc, char** argv) {
    try {
        std::vector<std::string> arguments = files::commandLine(argc, argv);
        const std::string executableFolder = files::executableDirectory(arguments.front());
        arguments.erase(arguments.begin());
        App app;
        std::string input, snapshot, query;
        int anchor = -1, width = 120, height = 32;
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            const std::string option = arguments[i];
            if (option == "--help" || option == "-h") { usage(); return 0; }
            if (option != "--input" && option != "--output-dir" && option != "--anchor-id" && option != "--snapshot" && option != "--width" && option != "--height" && option != "--view" && option != "--query") throw std::runtime_error("Unknown option: " + option);
            if (++i >= arguments.size() || arguments[i].compare(0, 2, "--") == 0) throw std::runtime_error("Missing value for " + option);
            const std::string value = arguments[i];
            if (option == "--input") input = value;
            else if (option == "--output-dir") { app.output = files::absolute(value); app.outputExplicit = true; }
            else if (option == "--anchor-id") anchor = number(value);
            else if (option == "--snapshot") snapshot = value;
            else if (option == "--width") width = number(value);
            else if (option == "--height") height = number(value);
            else if (option == "--query") query = value;
            else if (value == "map") app.view = 0;
            else if (value == "links") app.view = 1;
            else if (value == "keys") app.view = 2;
            else throw std::runtime_error("View must be map, links or keys.");
        }
        if (width < 1 || width > 320 || height < 1 || height > 120) throw std::runtime_error("Snapshot size must be 1..320 columns and 1..120 rows.");
        if (input.empty() && files::exists("maxfield-portals.txt")) input = "maxfield-portals.txt";
        if (input.empty()) {
            const auto candidate = files::join(executableFolder, "maxfield-portals.txt");
            if (files::exists(candidate)) input = candidate;
        }
        if (app.output.empty()) app.output = files::join(files::absolute("."), "fan-output");
        if (!input.empty()) app.load(input);
        if (anchor >= 0) { app.anchor = anchor; app.preview(); }
        if (!query.empty()) { app.query = query; app.filter(); }
        if (!snapshot.empty()) {
            if (!input.empty() && !app.loaded()) throw std::runtime_error(app.status);
            files::write(snapshot, render(app, width, height).render(false));
            return 0;
        }
        Terminal terminal;
        bool redraw = true;
        while (app.running) {
            const auto size = terminal.size();
            if (redraw) std::cout << render(app, size.first, size.second).render(true) << std::flush;
            const Key key = terminal.read();
            app.handle(key, size.second);
            redraw = key.kind != KeyKind::None;
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n'; return 1;
    }
}
#endif
