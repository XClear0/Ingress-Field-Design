#include "module-jobs.h"
#include <iostream>
#include <thread>
#include <csignal>
#ifndef IFD_MODULE_ID
#define IFD_MODULE_ID "hcf"
#endif
namespace {
volatile std::sig_atomic_t interrupted=0;
void interrupt(int) {interrupted=1;}
int number(const std::string& value) {
    if(value.empty() || value.find_first_not_of("0123456789")!=std::string::npos) throw std::runtime_error("Expected a non-negative integer.");
    return std::stoi(value);
}
}
int main(int argc,char**argv) {
    try {
        const auto args=fanfield::files::commandLine(argc,argv);const auto& module=ifd::modules()[ifd::moduleIndex(IFD_MODULE_ID)];
        std::string input="maxfield-portals.txt",output="fan-result.txt",directory,groupA,groupB,more;int solution=0;bool list=false;
        ifd::Settings settings;
        for(std::size_t i=1;i<args.size();++i) {
            const auto option=args[i];
            if(option=="--help" || option=="-h") {
                std::cout<<module.title<<"\n--input FILE --output fan-result.txt --list-portals\n"
                    "--group-a IDS --group-b IDS --more-keys IDS --layers 3..7\n"
                    "--start-id N fixes the walking start; --route FILE supplies an optional route seed.\n"
                    "--solution N selects a report solution; --output-dir DIRECTORY keeps all job files there.\n"
                    "All modules accept Exporter TXT / Bookmarks / Plan JSON and export common reports, Overlay TXT/CSV and walking routes.\n";return 0;
            }
            if(option=="--list-portals") {list=true;continue;}
            if(option!="--input" && option!="--output" && option!="--output-dir" && option!="--group-a" && option!="--group-b" && option!="--more-keys" && option!="--layers" && option!="--start-id" && option!="--route" && option!="--solution") throw std::runtime_error("Unknown option: "+option);
            if(++i>=args.size() || args[i].empty() || args[i].compare(0,2,"--")==0) throw std::runtime_error("Missing value for "+option);
            const auto value=args[i];
            if(option=="--input") input=value;else if(option=="--output") output=value;else if(option=="--output-dir") directory=value;
            else if(option=="--group-a") groupA=value;else if(option=="--group-b") groupB=value;else if(option=="--more-keys") more=value;
            else if(option=="--layers") settings.layers=number(value);else if(option=="--start-id") settings.startId=number(value);
            else if(option=="--route") settings.route=ifd::fs::absolute(value);else {solution=number(value)-1;if(solution<0) throw std::runtime_error("Solution numbers start at 1.");}
        }
        const auto data=ifd::loadData(input,solution);
        if(list) {std::cout<<"ID\tName\tLatLng\tKeys\tSBUL\n";for(const auto& p:data.document["portals"]) std::cout<<p["id"].asInt()<<'\t'<<p["name"].asString()<<'\t'<<p["latlng"].asString()<<'\t'<<p["keys"].asInt()<<'\t'<<(p["sbul"].asBool() ? "yes":"no")<<'\n';return 0;}
        auto roles=ifd::initialRoles(data,module);
        if(!groupA.empty() || !groupB.empty() || !more.empty()) {
            roles.assign(roles.size(),0);
            const auto assign=[&](const std::string& values,int role){std::istringstream stream(values);std::string part;while(std::getline(stream,part,',')) {const int id=number(part);if(id>=static_cast<int>(roles.size()) || roles[id]) throw std::runtime_error("Invalid or repeated group Portal ID.");roles[id]=role;}};
            if(!groupA.empty()) assign(groupA,1);if(!groupB.empty()) assign(groupB,2);if(!more.empty()) assign(more,3);
        }
        const auto report=ifd::fs::absolute(output);
        const auto root=directory.empty() ? ifd::fs::join(ifd::fs::parent(report),"planner-jobs"):ifd::fs::absolute(directory);
        ifd::Task task;task.start(data,module,roles,settings,ifd::fs::executableDirectory(args[0]),root);
        std::signal(SIGINT,interrupt);std::signal(SIGTERM,interrupt);
        while(task.process.running) {if(interrupted) {task.cancel();return 130;}task.poll();if(task.process.running) std::this_thread::sleep_for(std::chrono::milliseconds(100));}
        if(task.failed) {std::cerr<<task.message<<'\n';return 1;}
        fanfield::exportPlan(task.bestResult,report);
        std::cout<<task.message<<"\nReport: "<<report<<'\n';return 0;
    } catch(const std::exception& error) {std::cerr<<"Error: "<<error.what()<<'\n';return 1;}
}
