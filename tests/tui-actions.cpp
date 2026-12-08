#define FANFIELD_TUI_NO_MAIN
#include "../src/FanField/fan-tui.cpp"

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

int main(int argc, char** argv) {
    try {
        const auto arguments = fanfield::files::commandLine(argc, argv);
        require(arguments.size() == 3, "Expected sample input and a temporary test directory.");
        const auto root = files::absolute(arguments[2]);
        const auto input = files::join(root, "portals.txt");
        const auto original = files::read(arguments[1]);
        files::write(input, original);
        App app;
        app.load(input);
        require(app.loaded() && !app.ready(), "Loading must not choose or generate a plan.");
        render(app, 80, 24);
        require(!app.ready(), "Rendering must not turn an empty preview into an exportable result.");
        app.handle(Key(KeyKind::F6), 32);
        require(app.error && !files::exists(files::join(root, "fan-output")), "Export without an anchor must not write files.");
        app.handle(Key(KeyKind::Enter), 32);
        require(app.ready() && app.anchor == 0 && app.result["plan"]["linkCount"].asInt() == 7, "Enter must select and preview the highlighted anchor.");
        app.handle(Key(KeyKind::Character, "/"), 32);
        app.handle(Key(KeyKind::Character, "North"), 32);
        require(app.matches.size() == 3, "Search must filter the visible Portals.");
        app.handle(Key(KeyKind::Escape), 32);
        require(app.matches.size() == 5 && app.anchor == 0, "Clearing search must retain the chosen anchor.");
        app.handle(Key(KeyKind::Down), 32);
        require(app.anchor == 0, "Moving the cursor must not silently change the anchor.");
        app.handle(Key(KeyKind::Up), 32);
        app.handle(Key(KeyKind::Tab), 32);
        require(app.view == 1 && render(app, 120, 32).render(false).find("#1 -> #0 Anchor") != std::string::npos, "Links view must display planned directions.");
        app.handle(Key(KeyKind::Tab), 32);
        require(app.view == 2 && render(app, 120, 32).render(false).find("NEED / HAVE / FARM") != std::string::npos, "Keys view must show inventory and shortages.");
        app.handle(Key(KeyKind::Tab),32);
        require(app.view==3 && render(app,120,32).render(false).find("WALKING ROUTE")!=std::string::npos,"The fourth view must expose walking visits.");
        app.handle(Key(KeyKind::Character,"s"),32);
        require(app.startId==0 && app.result["plan"]["walkingRoute"]["startInputId"].asInt()==0,"S must set the highlighted walking start independently of the anchor.");
        app.handle(Key(KeyKind::Character,"x"),32);
        require(app.startId==-1 && app.result["plan"]["walkingRoute"]["startInputId"].isNull(),"X must restore a free walking start.");
        const auto output = files::join(root, "nested/output");
        app.handle(Key(KeyKind::F3), 32);
        app.handle(Key(KeyKind::Clear), 32);
        app.handle(Key(KeyKind::Character, output), 32);
        app.handle(Key(KeyKind::Enter), 32);
        require(!files::exists(output), "Output selection must not create directories before export.");
        app.handle(Key(KeyKind::Character, "g"), 32);
        require(!app.error && files::list(output).size() == 7, "Export must create the seven common plan and route files.");
        const auto csv = files::read(files::join(output, "agent_assignments.csv"));
        require(csv.find("LinkNum,Agent,OriginNum") == 0, "Exported CSV must retain Overlay column names.");
        files::write(input, original + "\n# externally changed\n");
        app.output = files::join(root, "blocked");
        app.handle(Key(KeyKind::F6), 32);
        require(app.error && app.status.find("changed on disk") != std::string::npos && !files::exists(app.output), "Changed input must invalidate export without writing files.");
        app.load(files::join(root, "missing.txt"));
        render(app, 80, 24);
        app.handle(Key(KeyKind::F6), 32);
        require(!app.loaded() && !app.ready(), "A failed load must discard the previous plan.");
        app.handle(Key(KeyKind::F2), 32);
        require(app.mode == App::Mode::Files && !app.entries.empty(), "File browser must list the current directory.");
        app.handle(Key(KeyKind::Character, "p"), 32);
        app.handle(Key(KeyKind::Clear), 32);
        app.handle(Key(KeyKind::Character, input), 32);
        app.handle(Key(KeyKind::Enter), 32);
        require(app.loaded() && app.mode == App::Mode::Browse, "Manual file entry must recover from a failed load.");
        app.handle(Key(KeyKind::Enter), 32);
        const auto overwrite = files::join(root, "fan-result.txt");
        files::write(overwrite, original);
        app.load(overwrite); app.handle(Key(KeyKind::Enter), 32);
        app.output = root;
        app.handle(Key(KeyKind::F6), 32);
        require(app.error && files::read(overwrite) == original, "Export must not overwrite the input report path.");
        app.handle(Key(KeyKind::Character, "q"), 32);
        require(!app.running, "Q must exit the application.");
        std::cout << "TUI action tests passed.\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
