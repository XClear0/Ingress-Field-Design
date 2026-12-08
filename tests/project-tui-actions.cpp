#define IFD_TUI_NO_MAIN
#include "../src/Tui/project-tui.cpp"

void require(bool value, const std::string& message) { if (!value) throw std::runtime_error(message); }
int main(int argc, char** argv) {
    try {
        const auto arguments = files::commandLine(argc,argv);
        require(arguments.size()==3,"Expected a sample input and a temporary directory.");
        Suite app; app.bin=files::executableDirectory(arguments[0]);
        const std::string output=files::join(files::absolute(arguments[2]),"中文 task output & literal");
        const auto press=[&](KeyKind key,const std::string& text="") { app.handle(Key(key,text),32); };
        const auto type=[&](const std::string& text) { press(KeyKind::Character,text); };
        require(renderSuite(app,120,32).render(false).find("RESWUE")!=std::string::npos,"Startup must list every project module.");
        type("2"); require(app.page==Suite::Page::Legacy && app.module().id=="baf","Menu number must select BAF.");
        press(KeyKind::F2); require(app.modal==Suite::Modal::Files,"F2 must open the file browser.");
        type("p"); press(KeyKind::Clear); type(files::absolute(arguments[1])); press(KeyKind::Enter);
        require(app.loaded() && app.matches.size()==5,"File browser path entry must load Exporter data.");
        type("/"); type("North"); press(KeyKind::Enter);
        require(app.matches.size()==3 && !app.searching,"Portal filtering must work in legacy modules.");
        press(KeyKind::Escape); press(KeyKind::Home); type("1"); press(KeyKind::Down); type("2");
        require(app.roles[0]==1 && app.roles[1]==2,"BAF roles must follow input Portal IDs.");
        press(KeyKind::F3); press(KeyKind::Clear); type(output); press(KeyKind::Enter);
        require(app.output==output && !files::exists(output),"Setting an output path must not write a task.");
        press(KeyKind::F5);
        require(app.task.process.running && !app.error,"F5 must start the selected real engine asynchronously.");
        require(renderSuite(app,80,24).render(false).find("RUNNING")!=std::string::npos,"Running tasks must remain visible.");
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);
        while(app.task.process.running && std::chrono::steady_clock::now()<deadline) { app.tick(); std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
        require(!app.task.process.running && !app.task.failed && !app.task.outputs.empty(),"A completed engine must publish result files.");
        require(files::read(files::join(app.task.directory,"fan-result.txt")).find("Plan JSON:")!=std::string::npos,"Every module must publish the common planning report.");
        press(KeyKind::Enter); require(app.page==Suite::Page::Viewer,"Enter must open the selected result.");
        type("i");
        require(!app.error && app.loaded() && app.data.document["sourcePlan"].isObject(),"A common Plan report must work as input even without real GUIDs.");
        press(KeyKind::Escape); press(KeyKind::F4); type("4");
        type(" "); type("l");
        require(app.module().id=="morekeys" && app.settings.layers==4 && app.roles[0]==3,"MoreKeys and level controls must update the next task settings.");
        press(KeyKind::F4); type("8"); type("w");
        require(app.modal==Suite::Modal::Files && app.target==Suite::Target::Route,"SingleWork must offer its route file chooser.");
        press(KeyKind::Escape); press(KeyKind::F4); type("1");
        require(app.page==Suite::Page::Fan && app.fan.loaded(),"The shared menu must return to the existing FanField workspace.");
        press(KeyKind::Enter); require(app.fan.ready(),"The original FanField preview must still work.");
        press(KeyKind::F4); type("2"); press(KeyKind::Home); type("1"); press(KeyKind::Down); type("2");
        press(KeyKind::F5); require(app.task.process.running,"A second task must start without overwriting the first.");
        const std::string cancelled=app.task.directory;
        type("c");
        require(app.task.process.cancelled && !app.task.process.running && app.task.failed,"C must stop the child task and update its state.");
        require(files::exists(cancelled),"Cancelled task logs must remain available.");
        type("q"); require(!app.running,"Q must exit the suite.");
        std::cout<<"Project TUI action tests passed.\n"; return 0;
    } catch(const std::exception& failure) { std::cerr<<failure.what()<<'\n'; return 1; }
}
