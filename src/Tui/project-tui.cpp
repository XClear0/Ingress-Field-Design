#define FANFIELD_TUI_NO_MAIN
#include "../FanField/fan-tui.cpp"
#include "module-jobs.h"
#include <thread>
#include <csignal>

namespace {
std::vector<std::string> textLines(const std::string& content, int width) {
    std::vector<std::string> lines;
    std::istringstream stream(content); std::string line;
    while (std::getline(stream, line)) {
        const auto parts = wrapped(line, std::max(1, width));
        if (parts.empty()) lines.push_back("");
        else lines.insert(lines.end(), parts.begin(), parts.end());
    }
    return lines;
}
std::string previewFile(const std::string& path) {
    FILE* file = files::open(path, "rb");
    if (!file) throw std::runtime_error("Cannot open result: " + path);
    std::vector<char> buffer(2*1024*1024);
    const std::size_t count = std::fread(buffer.data(), 1, buffer.size(), file);
    const bool more = std::fgetc(file) != EOF; std::fclose(file);
    return std::string(buffer.data(), count) + (more ? "\n[Preview limited to 2 MiB; the complete file is saved on disk.]\n" : "");
}
struct Suite {
    enum class Page { Menu, Fan, Legacy, Viewer };
    enum class Modal { None, Files, Path, Help };
    enum class Target { Input, Output, Route };
    App fan;
    ifd::Data data;
    ifd::Settings settings;
    ifd::Task task;
    std::vector<int> roles, matches;
    std::vector<files::Entry> entries;
    std::string bin, output, query, status = "Choose a module with arrows / Enter, or keys 1-8.", draft, folder, viewer, viewerPath;
    int selected = 0, menuCursor = 0, cursor = 0, scroll = 0, detail = 0, resultCursor = 0, fileCursor = 0, fileScroll = 0, viewerScroll = 0;
    bool running = true, error = false, searching = false, outputExplicit = false;
    Page page = Page::Menu;
    Modal modal = Modal::None;
    Target target = Target::Input;
    const ifd::Module& module() const { return ifd::modules()[selected]; }
    bool loaded() const { return data.document["portals"].isArray() && !data.document["portals"].empty(); }
    void message(const std::string& text, bool failed = false) { status = text; error = failed; }
    void filter() {
        matches.clear(); const std::string needle = lower(query);
        for (const auto& p : data.document["portals"]) {
            const std::string hay = std::to_string(p["id"].asInt()) + " " + p["name"].asString() + " " + p["latlng"].asString();
            if (lower(hay).find(needle) != std::string::npos) matches.push_back(p["id"].asInt());
        }
        cursor = scroll = 0;
    }
    void load(const std::string& path, int solution = 0) {
        if (task.process.running) throw std::runtime_error("Cancel the running task before changing its input.");
        ifd::Data next = ifd::loadData(path, solution);
        if(!data.path.empty() && (data.path!=next.path || data.solution!=next.solution)) settings.startId=-1;
        data = next; roles = ifd::initialRoles(data, module()); query.clear(); filter(); modal = Modal::None;
        if (!outputExplicit) output = files::join(files::parent(data.path), "field-output");
        message("Loaded " + std::to_string(matches.size()) + " Portals. " + module().hint);
    }
    void choose(int index) {
        if (task.process.running) { message("A task is running. C cancels it; wait before switching modules.", true); return; }
        const bool changed = selected != index;
        selected = menuCursor = index; modal = Modal::None;
        if (!index) {
            page = Page::Fan;
            if (fan.input.empty() && loaded()) fan.load(data.path);
            if(fan.input==data.path && fan.startId!=settings.startId) {fan.startId=settings.startId;if(fan.ready()) fan.preview();}
        } else {
            page = Page::Legacy; detail = 0;
            if (!loaded() && !fan.input.empty()) {
                try { load(fan.input); } catch (const std::exception& failure) { message(failure.what(), true); return; }
            } else if (loaded() && changed) roles = ifd::initialRoles(data, module());
            message(module().hint);
        }
    }
    void setRole(int value) {
        if (!loaded() || matches.empty()) return;
        const int id = matches[cursor];
        if (module().id == "baf") {
            if (value == 3) return;
            if (value) for (int& role : roles) if (role == value) role = 0;
            roles[id] = value;
        } else if (module().id == "mult") roles[id] = value == 3 ? 0 : value;
        else if (module().id == "morekeys") roles[id] = roles[id] == 3 ? 0 : 3;
        message(module().hint);
    }
    void start() {
        if (!loaded()) throw std::runtime_error("Open a Portal/Bookmarks file with F2 first.");
        task.start(data, module(), roles, settings, bin, output);
        resultCursor = 0; detail = 0; message(task.message);
    }
    bool tick() {
        if (task.poll()) { message(task.message, task.failed); detail = task.finished && !task.failed ? 1 : 0; return true; }
        return task.process.running;
    }
    void browse(const std::string& directory) {
        folder = files::absolute(directory); entries = files::list(folder);
        const std::string parent = files::parent(folder);
        if (parent != folder) entries.insert(entries.begin(), {"..", parent, true});
        fileCursor = fileScroll = 0; modal = Modal::Files;
    }
    void open(Target value) {
        target = value;
        const std::string path = value == Target::Route ? settings.route : data.path;
        browse(path.empty() ? files::absolute(".") : files::parent(path));
    }
    void applyPath(std::string path) {
        if (path.size() >= 2 && path.front() == '"' && path.back() == '"') path = path.substr(1, path.size()-2);
        if (path.empty()) throw std::runtime_error("Path is empty.");
        if (target == Target::Output) { output = files::absolute(path); outputExplicit = true; modal = Modal::None; message("Output set; Run creates a new task folder here."); }
        else if (files::directory(path)) browse(path);
        else if (target == Target::Route) {
            ifd::parse(ifd::clean(files::read(path)));
            settings.route = files::absolute(path); modal = Modal::None; message("Optional route seed selected. Execution constraints and distance optimization still apply.");
        } else load(path);
    }
    void openResult() {
        if (task.outputs.empty()) return;
        resultCursor = std::max(0, std::min(resultCursor, static_cast<int>(task.outputs.size())-1));
        viewerPath = files::join(task.directory, task.outputs[resultCursor]);
        viewer = previewFile(viewerPath); viewerScroll = 0; error = false; page = Page::Viewer;
    }
    void handle(const Key& key, int height) {
        try { handleKey(key, height); }
        catch (const std::exception& failure) { message(failure.what(), true); }
    }
    void handleKey(const Key& key, int height) {
        const std::string ch = lower(key.text);
        if (key.kind == KeyKind::Quit) { if (task.process.running) task.cancel(); running = false; return; }
        if (key.kind == KeyKind::None || key.kind == KeyKind::Resize) return;
        if (page == Page::Fan) {
            if (key.kind == KeyKind::F4 || (ch == "m" && fan.mode == App::Mode::Browse)) {if(data.path.empty() || data.path==fan.input) settings.startId=fan.startId;page = Page::Menu; menuCursor = 0; return; }
            fan.handle(key, height); running = fan.running; return;
        }
        if (modal == Modal::Help) { if (key.kind == KeyKind::Escape || key.kind == KeyKind::Enter || ch == "q") modal = Modal::None; return; }
        if (modal == Modal::Path) {
            if (key.kind == KeyKind::Escape) modal = Modal::None;
            else if (key.kind == KeyKind::Clear) draft.clear();
            else if (key.kind == KeyKind::Backspace) popCharacter(draft);
            else if (key.kind == KeyKind::Character) draft += key.text;
            else if (key.kind == KeyKind::Enter) applyPath(draft);
            return;
        }
        if (modal == Modal::Files) {
            if (key.kind == KeyKind::Escape) modal = Modal::None;
            else if (key.kind == KeyKind::Up || ch == "k") fileCursor = std::max(0, fileCursor-1);
            else if (key.kind == KeyKind::Down || ch == "j") fileCursor = std::min(std::max(0,static_cast<int>(entries.size())-1),fileCursor+1);
            else if (key.kind == KeyKind::PageUp) fileCursor = std::max(0,fileCursor-height+12);
            else if (key.kind == KeyKind::PageDown) fileCursor = std::min(std::max(0,static_cast<int>(entries.size())-1),fileCursor+height-12);
            else if (key.kind == KeyKind::Home) fileCursor = 0;
            else if (key.kind == KeyKind::End) fileCursor = std::max(0,static_cast<int>(entries.size())-1);
            else if (key.kind == KeyKind::Backspace || key.kind == KeyKind::Left) browse(files::parent(folder));
            else if (ch == "p") { draft = target == Target::Route ? settings.route : data.path; if (draft.empty()) draft = folder; modal = Modal::Path; }
            else if (key.kind == KeyKind::Enter && !entries.empty()) applyPath(entries[fileCursor].path);
            return;
        }
        if (page == Page::Viewer) {
            if (key.kind == KeyKind::Escape) page = Page::Legacy;
            else if (ch == "q") running = false;
            else if (key.kind == KeyKind::F4 || ch == "m") page = Page::Menu;
            else if (key.kind == KeyKind::Down || ch == "j") ++viewerScroll;
            else if (key.kind == KeyKind::Up || ch == "k") viewerScroll = std::max(0,viewerScroll-1);
            else if (key.kind == KeyKind::PageDown) viewerScroll += std::max(1,height-7);
            else if (key.kind == KeyKind::PageUp) viewerScroll = std::max(0,viewerScroll-height+7);
            else if (key.kind == KeyKind::Home) viewerScroll = 0;
            else if (key.kind == KeyKind::End) viewerScroll = 100000000;
            else if (ch == "i") { load(viewerPath); page = Page::Legacy; message("Result loaded as input. F4 selects the next module."); }
            return;
        }
        if (searching) {
            if (key.kind == KeyKind::Escape) { searching = false; query.clear(); filter(); }
            else if (key.kind == KeyKind::Enter) searching = false;
            else if (key.kind == KeyKind::Backspace) { popCharacter(query); filter(); }
            else if (key.kind == KeyKind::Clear) { query.clear(); filter(); }
            else if (key.kind == KeyKind::Character) { query += key.text; filter(); }
            return;
        }
        if (ch == "q") { if (task.process.running) task.cancel(); running = false; return; }
        if (key.kind == KeyKind::F1 || ch == "h" || ch == "?") { modal = Modal::Help; return; }
        if (page == Page::Menu) {
            if (key.kind == KeyKind::Up || ch == "k") menuCursor = std::max(0,menuCursor-1);
            else if (key.kind == KeyKind::Down || ch == "j") menuCursor = std::min(7,menuCursor+1);
            else if (key.kind == KeyKind::Home) menuCursor = 0;
            else if (key.kind == KeyKind::End) menuCursor = 7;
            else if (key.kind == KeyKind::Enter) choose(menuCursor);
            else if (ch.size()==1 && ch[0]>='1' && ch[0]<='8') choose(ch[0]-'1');
            return;
        }
        if (task.process.running) {
            if (ch == "c" || key.kind == KeyKind::Escape) { task.cancel(); message(task.message,true); }
            else message("Task running. C / Esc cancels; Q cancels and exits.");
            return;
        }
        if (key.kind == KeyKind::F4 || ch == "m") { page = Page::Menu; menuCursor = selected; }
        else if (key.kind == KeyKind::F2 || ch == "o") open(Target::Input);
        else if (key.kind == KeyKind::F3 || ch == "d") { target = Target::Output; draft = output; modal = Modal::Path; }
        else if (ch == "w") open(Target::Route);
        else if (ch == "s" && !matches.empty()) {settings.startId=matches[cursor];message("Walking start set to #"+std::to_string(settings.startId));}
        else if (ch == "x") {settings.startId=-1;message("Walking start is free.");}
        else if (key.kind == KeyKind::F5 || ch == "r") start();
        else if (key.kind == KeyKind::Tab) detail = (detail+1)%2;
        else if (ch == "/") { searching = true; detail = 0; }
        else if (ch == "l" && (module().id == "hcf" || module().id == "morekeys" || module().id == "reswue" || module().id == "single")) settings.layers = settings.layers == 7 ? 3 : settings.layers+1;
        else if ((ch == "[" || ch == "]") && loaded() && data.solutionCount > 1) load(data.path, std::max(0,std::min(data.solutionCount-1,data.solution+(ch=="]" ? 1 : -1))));
        else if (key.kind == KeyKind::Escape) { query.clear(); filter(); }
        else if (detail == 1 && key.kind == KeyKind::Enter) openResult();
        else if (detail == 1 && (key.kind == KeyKind::Up || key.kind == KeyKind::Down)) resultCursor = std::max(0,std::min(std::max(0,static_cast<int>(task.outputs.size())-1),resultCursor+(key.kind==KeyKind::Down ? 1 : -1)));
        else if (key.kind == KeyKind::Up || ch == "k") cursor = std::max(0,cursor-1);
        else if (key.kind == KeyKind::Down || ch == "j") cursor = std::min(std::max(0,static_cast<int>(matches.size())-1),cursor+1);
        else if (key.kind == KeyKind::PageUp) cursor = std::max(0,cursor-std::max(1,height-14));
        else if (key.kind == KeyKind::PageDown) cursor = std::min(std::max(0,static_cast<int>(matches.size())-1),cursor+std::max(1,height-14));
        else if (key.kind == KeyKind::Home) cursor = 0;
        else if (key.kind == KeyKind::End) cursor = std::max(0,static_cast<int>(matches.size())-1);
        else if (ch == "0" || ch == "1" || ch == "2") setRole(ch[0]-'0');
        else if (ch == " " || key.kind == KeyKind::Enter) {
            if (module().id == "morekeys") setRole(3);
            else if (!matches.empty() && (module().id == "baf" || module().id == "mult")) setRole((roles[matches[cursor]]+1)%3);
        }
    }
};

Screen renderSuite(Suite& app, int width, int height) {
    if (app.page == Suite::Page::Fan) {
        Screen screen = render(app.fan,width,height);
        if (height>=24 && width>=80) screen.text(width-18,0,"F4/M ALL TOOLS",Style(231,23,true),17);
        return screen;
    }
    Screen screen(width,height);
    const Style accent(117,234,true), muted(244), header(231,23,true);
    screen.fill(0,0,width,header); screen.text(2,0,"INGRESS FIELD DESIGN / ALL TOOLS",header,width-4);
    if (width<80 || height<24) { screen.text(2,3,"Resize terminal to at least 80 x 24.",accent,width-4); return screen; }
    if (app.page == Suite::Page::Menu) {
        screen.text(2,2,"Select a module. Arrows / Enter or keys 1-8.",accent,width-4);
        const int split = std::max(37,width/2);
        screen.box(1,4,split-2,height-8,"PROJECT MODULES"); screen.box(split,4,width-split-1,height-8,"DETAILS");
        for (int i=0; i<8; ++i) {
            const Style style(252,i==app.menuCursor ? 24 : 234,i==app.menuCursor);
            screen.fill(2,6+i,split-4,style);
            screen.text(3,6+i,std::to_string(i+1)+"  "+ifd::modules()[i].title,style,split-6);
        }
        const auto& module = ifd::modules()[app.menuCursor];
        const auto lines = textLines(module.description+"\n\n"+module.hint+"\n\n"+(app.menuCursor ? "Run creates a new task folder. Logs and results stay available in the TUI." : "Exporter TXT / Bookmarks JSON. Map, links, keys and AP; Overlay export."),width-split-5);
        for (std::size_t i=0;i<lines.size() && static_cast<int>(i)<height-11;++i) screen.text(split+2,6+static_cast<int>(i),lines[i],Style(),width-split-5);
    } else if (app.page == Suite::Page::Viewer) {
        screen.text(2,2,pathLabel(app.viewerPath,width-4),accent,width-4);
        const auto lines = textLines(app.viewer,width-6);
        const int rows = height-9;
        app.viewerScroll = std::max(0,std::min(app.viewerScroll,std::max(0,static_cast<int>(lines.size())-rows)));
        screen.box(1,3,width-2,height-7,"RESULT VIEWER");
        for (int i=0;i<rows && app.viewerScroll+i<static_cast<int>(lines.size());++i) screen.text(3,4+i,lines[app.viewerScroll+i],Style(),width-6);
        screen.text(2,height-3,"Arrows/PgUp/PgDn scroll | I use result as input | Esc back | F4 modules",muted,width-4);
        screen.text(2,height-2,app.error ? "ERROR: "+app.status : "Line "+std::to_string(app.viewerScroll+1)+" / "+std::to_string(lines.size())+" | Q Quit",app.error ? Style(217,52) : accent,width-4);
        return screen;
    } else {
        std::string title=app.module().title;
        if(app.module().id=="hcf" || app.module().id=="morekeys") title+=" | LEVEL "+std::to_string(app.settings.layers);
        if(app.data.solutionCount>1) title+=" | solution "+std::to_string(app.data.solution+1)+"/"+std::to_string(app.data.solutionCount);
        screen.text(2,2,title,accent,width-4);
        screen.text(2,3,"INPUT  "+pathLabel(app.data.path,width-12),Style(),width-4);
        screen.text(2,4,"OUTPUT "+pathLabel(app.output,width-12),Style(),width-4);
        const int split = std::max(37,width/2), rows = height-15, right = width-split-1;
        screen.box(1,6,split-2,height-10,"PORTALS "+std::to_string(app.matches.size())+" / "+std::to_string(app.data.document["portals"].size()));
        screen.text(3,7,"/ "+app.query+(app.searching ? "_" : ""),muted,split-6);
        screen.text(3,8,"ID  ROLE  NAME",accent,split-6);
        if (app.cursor<app.scroll) app.scroll=app.cursor;
        if (app.cursor>=app.scroll+rows) app.scroll=app.cursor-rows+1;
        for (int row=0;row<rows && app.scroll+row<static_cast<int>(app.matches.size());++row) {
            const int index=app.scroll+row,id=app.matches[index],role=app.roles[id];
            const auto& portal=app.data.document["portals"][id];
            const Style style(252,index==app.cursor && !app.detail ? 24 : 234,index==app.cursor);
            screen.fill(2,9+row,split-4,style);
            screen.text(3,9+row,std::to_string(id)+"   "+(role==1 ? "A" : role==2 ? "B" : role==3 ? "K" : ".")+"    "+portal["name"].asString(),style,split-6);
        }
        screen.box(split,6,right,6,"SETTINGS");
        const std::string hint = app.module().hint+"\nStart: "+(app.settings.startId<0 ? "free (S sets highlighted Portal)" : "#"+std::to_string(app.settings.startId))+" | X free";
        const auto lines=textLines(hint,right-4);
        for(std::size_t i=0;i<lines.size() && i<3;++i) screen.text(split+2,7+static_cast<int>(i),lines[i],Style(),right-4);
        screen.text(split+2,10,!app.loaded() ? "Open an input file with F2 / O." : "Exporter / Bookmarks / Plan -> Overlay + route",muted,right-4);
        screen.box(split,12,right,height-16,app.task.process.running ? "RUNNING / C CANCELS" : app.detail ? "FILES: "+app.task.module.id+" / ENTER OPEN" : "TASK LOG / TAB FILES");
        const int count=height-19;
        if (app.task.process.running || !app.detail) {
            const auto log=textLines(ifd::logTail(app.task.log),right-4);
            const int begin=std::max(0,static_cast<int>(log.size())-count);
            for(int i=0;i<count && begin+i<static_cast<int>(log.size());++i) screen.text(split+2,13+i,log[begin+i],Style(),right-4);
            if(app.task.process.running) screen.text(split+2,height-6,"Elapsed "+std::to_string(app.task.process.elapsed())+"s | C/Esc cancels",accent,right-4);
            else if(app.task.directory.empty()) screen.text(split+2,13,"F5 / R: validate and run this module.",muted,right-4);
        } else {
            const int start=std::max(0,app.resultCursor-count+1);
            for(int i=0;i<count && start+i<static_cast<int>(app.task.outputs.size());++i) {
                const Style style(252,start+i==app.resultCursor ? 24 : 234,start+i==app.resultCursor);
                screen.text(split+2,13+i,app.task.outputs[start+i],style,right-4);
            }
            if (app.task.outputs.empty()) screen.text(split+2,13,"No completed result files yet.",muted,right-4);
        }
    }
    screen.fill(0,height-3,width,Style(app.error ? 217 : 157,app.error ? 52 : 22));
    screen.text(1,height-3,(app.error ? "ERROR: " : "")+app.status,Style(app.error ? 217 : 157,app.error ? 52 : 22),width-2);
    screen.text(1,height-2,app.page==Suite::Page::Menu ? "Arrows Select  Enter Open  1-8 Choose Module  F1 Help  Q Quit" : "F4/M Modules  F2/O Input  F3/D Output  F5/R Run  Tab Log/Files  F1 Help",Style(),width-2);
    screen.text(1,height-1,app.page==Suite::Page::Menu ? "FanField, BAF, HCF, MoreKeys, MultField, TriField, RESWUE, SingleWork" : app.module().hint,muted,width-2);
    if(app.modal != Suite::Modal::None) {
        const int w=std::min(width-8,100),h=app.modal==Suite::Modal::Files ? height-8 : app.modal==Suite::Modal::Help ? 18 : 9;
        const int x=(width-w)/2,y=(height-h)/2;
        for(int row=y;row<y+h;++row) screen.fill(x,row,w,Style());
        screen.box(x,y,w,h,app.modal==Suite::Modal::Files ? "OPEN FILE" : app.modal==Suite::Modal::Help ? "ALL TOOLS HELP" : "PATH");
        if(app.modal==Suite::Modal::Files) {
            screen.text(x+2,y+1,pathLabel(app.folder,w-4),accent,w-4);
            const int count=h-5;
            if(app.fileCursor<app.fileScroll) app.fileScroll=app.fileCursor;
            if(app.fileCursor>=app.fileScroll+count) app.fileScroll=app.fileCursor-count+1;
            for(int i=0;i<count && app.fileScroll+i<static_cast<int>(app.entries.size());++i) {
                const int index=app.fileScroll+i; const auto& entry=app.entries[index];
                const Style style(252,index==app.fileCursor ? 24 : 234,index==app.fileCursor);
                screen.fill(x+1,y+2+i,w-2,style); screen.text(x+2,y+2+i,(entry.directory ? "[DIR] " : "      ")+entry.name,style,w-4);
            }
            screen.text(x+2,y+h-2,"Enter open | Backspace parent | P type path | Esc cancel",muted,w-4);
        } else if(app.modal==Suite::Modal::Path) {
            screen.text(x+2,y+2,pathLabel(app.draft+"_",w-4),Style(231,24),w-4);
            screen.text(x+2,y+4,"Enter apply | Ctrl+U clear | Backspace edit | Esc cancel",muted,w-4);
            if(app.error) screen.text(x+2,y+6,app.status,Style(217),w-4);
        } else {
            const std::vector<std::string> help={"F4 / M: choose any of the eight project modules.","F2 / O: Exporter TXT, Bookmarks or common Plan JSON/report.","F3 / D: output root. Each run gets a fresh task folder.","BAF: 1 / 2 select exactly two fixed base endpoints.","MultField: 1 / 2 assign groups A / B; 0 clears a role.","MoreKeys: Space marks high-key-stock Portals; L changes level.","L: HCF level, also used for RESWUE / SingleWork Portal input.","S: highlighted walking start. X: free start. W: route seed.","F5 / R: validate and run. C / Esc cancels a running task.","Tab: log / result files. Enter opens the highlighted result.","Result viewer: I uses that file as the next module's input.","FanField: Enter anchor, F5 preview, F6 export seven files.","All modules export common reports, Overlay files and routes.","Q / Ctrl+C: cancel any running task and exit."};
            for(std::size_t i=0;i<help.size();++i) screen.text(x+2,y+2+static_cast<int>(i),help[i],Style(),w-4);
        }
    }
    return screen;
}
}

#ifndef IFD_TUI_NO_MAIN
namespace {
volatile std::sig_atomic_t runInterrupted=0;
void interruptRun(int) {runInterrupted=1;}
int positiveNumber(const std::string& value, bool zero = true) {
    if(value.empty() || value.find_first_not_of("0123456789") != std::string::npos) throw std::runtime_error("Expected a non-negative integer.");
    const int result=std::stoi(value);
    if(!zero && result==0) throw std::runtime_error("Expected a positive integer.");
    return result;
}
void assignRoles(Suite& app,const std::string& value,int role) {
    std::istringstream stream(value); std::string part;
    while(std::getline(stream,part,',')) {
        const int id=positiveNumber(part);
        if(id>=static_cast<int>(app.roles.size())) throw std::runtime_error("Group Portal ID is out of range.");
        if(app.roles[id] && app.roles[id]!=role) throw std::runtime_error("A Portal cannot belong to two selected groups.");
        app.roles[id]=role;
    }
}
void suiteUsage() {
    std::cout<<"Usage: field-tui (fan-tui is also supported)\n"
        "Choose any module from the startup menu or press F4 / M.\n"
        "--module fan|baf|hcf|morekeys|mult|tri|reswue|single|menu\n"
        "--input FILE --output-dir DIRECTORY --layers 3..7 --route FILE --start-id N\n"
        "--group-a IDS --group-b IDS --more-keys IDS (comma-separated Portal IDs)\n"
        "--solution N selects a report solution (starts at 1).\n"
        "Fan options: --anchor-id N --view map|links|keys|route --query TEXT\n"
        "Diagnostics: --snapshot FILE --width 120 --height 32 (no task execution)\n"
        "--run executes any selected module without entering the TUI.\n";
}
}
int main(int argc,char**argv) {
    try {
        auto arguments=files::commandLine(argc,argv);
        Suite app; app.bin=files::executableDirectory(arguments[0]);
        app.output=files::join(files::absolute("."),"field-output");
        std::string input,module,snapshot,view,query,groupA,groupB,moreKeys;
        int anchor=-1,width=120,height=32,solution=0; bool run=false;
        for(std::size_t i=1;i<arguments.size();++i) {
            const auto option=arguments[i];
            if(option=="--help" || option=="-h") { suiteUsage(); return 0; }
            if(option=="--run") { run=true; continue; }
            if(option!="--input" && option!="--start-id" && option!="--output-dir" && option!="--module" && option!="--layers" && option!="--route" && option!="--group-a" && option!="--group-b" && option!="--more-keys" && option!="--solution" && option!="--anchor-id" && option!="--snapshot" && option!="--width" && option!="--height" && option!="--view" && option!="--query") throw std::runtime_error("Unknown option: "+option);
            if(++i>=arguments.size() || arguments[i].compare(0,2,"--")==0) throw std::runtime_error("Missing value for "+option);
            const auto value=arguments[i];
            if(option=="--input") input=value;
            else if(option=="--output-dir") { app.output=files::absolute(value); app.outputExplicit=true; app.fan.output=app.output; app.fan.outputExplicit=true; }
            else if(option=="--module") module=value;
            else if(option=="--start-id") app.settings.startId=positiveNumber(value);
            else if(option=="--layers") app.settings.layers=positiveNumber(value);
            else if(option=="--route") app.settings.route=files::absolute(value);
            else if(option=="--group-a") groupA=value;
            else if(option=="--group-b") groupB=value;
            else if(option=="--more-keys") moreKeys=value;
            else if(option=="--solution") solution=positiveNumber(value,false)-1;
            else if(option=="--anchor-id") anchor=positiveNumber(value);
            else if(option=="--snapshot") snapshot=value;
            else if(option=="--width") width=positiveNumber(value);
            else if(option=="--height") height=positiveNumber(value);
            else if(option=="--view") view=value;
            else if(option=="--query") query=value;
        }
        if(width<1 || width>320 || height<1 || height>120) throw std::runtime_error("Snapshot size must be 1..320 columns and 1..120 rows.");
        if(!snapshot.empty() && run) throw std::runtime_error("--snapshot never runs a task; do not combine it with --run.");
        const bool explicitInput=!input.empty();
        if(input.empty() && files::exists("maxfield-portals.txt")) input="maxfield-portals.txt";
        if(input.empty() && files::exists(files::join(app.bin,"maxfield-portals.txt"))) input=files::join(app.bin,"maxfield-portals.txt");
        const int selected=module.empty() || module=="menu" ? 0 : ifd::moduleIndex(module);
        if(!selected) {
            if(!input.empty()) app.fan.load(input);
            app.fan.startId=app.settings.startId;
            if(anchor>=0) { app.fan.anchor=anchor; app.fan.preview(); }
            if(!query.empty()) { app.fan.query=query; app.fan.filter(); }
            if(!view.empty()) {
                if(view!="map" && view!="links" && view!="keys" && view!="route") throw std::runtime_error("View must be map, links, keys or route.");
                app.fan.view=view=="map" ? 0 : view=="links" ? 1 : view=="keys" ? 2 : 3;
            }
            app.page=(module=="menu" || (module.empty() && !explicitInput)) ? Suite::Page::Menu : Suite::Page::Fan;
            if(!snapshot.empty() && !input.empty() && !app.fan.loaded()) throw std::runtime_error(app.fan.status);
        } else {
            app.choose(selected);
            if(!input.empty()) app.load(input,solution);
            if(!query.empty()) { app.query=query; app.filter(); }
            if(!groupA.empty() || !groupB.empty() || !moreKeys.empty()) {
                app.roles.assign(app.roles.size(),0);
                if(!groupA.empty()) assignRoles(app,groupA,1);
                if(!groupB.empty()) assignRoles(app,groupB,2);
                if(!moreKeys.empty()) assignRoles(app,moreKeys,3);
            }
            if(!view.empty()) { if(view!="logs" && view!="files") throw std::runtime_error("Legacy view must be logs or files."); app.detail=view=="files" ? 1 : 0; }
        }
        if(!snapshot.empty()) { files::write(snapshot,renderSuite(app,width,height).render(false)); return 0; }
        if(run) {
            if(!selected) {
                if(anchor<0) throw std::runtime_error("FanField --run requires --anchor-id N.");
                app.fan.exportFiles();if(app.fan.error) throw std::runtime_error(app.fan.status);std::cout<<app.fan.status<<'\n';return 0;
            }
            std::signal(SIGINT,interruptRun);std::signal(SIGTERM,interruptRun);
            app.start();
            while(app.task.process.running) {if(runInterrupted) {app.task.cancel();return 130;}app.tick(); if(app.task.process.running) std::this_thread::sleep_for(std::chrono::milliseconds(100)); }
            std::cout<<app.task.message<<'\n'; return app.task.failed ? 1 : 0;
        }
        Terminal terminal; bool redraw=true;
        while(app.running) {
            const auto size=terminal.size();
            if(redraw) std::cout<<renderSuite(app,size.first,size.second).render(true)<<std::flush;
            const Key key=terminal.read(); app.handle(key,size.second);
            redraw=app.tick() || key.kind!=KeyKind::None;
        }
        return 0;
    } catch(const std::exception& failure) { std::cerr<<"Error: "<<failure.what()<<'\n'; return 1; }
}
#endif
