#ifndef IFD_MODULE_JOBS_H
#define IFD_MODULE_JOBS_H
#include "../FanField/fan-api.h"
#include "process-job.h"
#include <array>
#include <cmath>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>

namespace ifd {
namespace fs = fanfield::files;
struct Module {
    std::string id, title, description, hint, folder, executable, result;
    int limit;
    bool labels;
};
inline const std::vector<Module>& modules() {
    static const std::vector<Module> list = {
        {"fan", "FanField / single-anchor AP", "Connect every Portal to one anchor; maximize linking and fielding AP.", "Enter anchor; F5 preview; F6 export Overlay files.", "FanField", "fan-choose", "fan-result.txt", 1000, false},
        {"baf", "BAF / nested fields", "Find a nested field chain sharing a fixed base link.", "1: first base endpoint; 2: second endpoint; 0: candidate.", "BAF", "baf-choose", "baf-result.txt", 1000, false},
        {"hcf", "HCF / homogeneous fields", "Search homogeneous field layouts at a selected level (3-7).", "L: change requested level; all Portals are candidates.", "HCF", "choose", "result.txt", 1000, true},
        {"morekeys", "HCF / MoreKeys", "Search HCF layouts with designated high-key-stock Portals.", "Space: toggle MoreKeys; L: requested level (3-7).", "HCF-MoreKeys", "morekey", "result.txt", 1000, true},
        {"mult", "MultField / two-sided fields", "Build nested fields on both sides of base groups A and B.", "1: group A; 2: group B; 0: candidate (multiple bases allowed).", "MultField", "mult-choose", "mult-result.txt", 1000, false},
        {"tri", "TriField / rotating triangles", "Search the legacy rotating triangle field layout.", "All Portals are candidates; maximum 400.", "TriField", "tri-choose", "tri-result.txt", 400, false},
        {"reswue", "HCF / RESWUE conversion", "Generate/import HCF structure and export a common execution plan plus RESWUE metadata.", "L: HCF level for Portal input; S: walking start; X: free start.", "HCF-RESWUEV1", "reswue", "reswue.txt", 1000, true},
        {"single", "HCF / single-agent actions", "Optimize execution of an imported Plan, or generate HCF from Portal input.", "Automatic walking route; S: start; X: free; W: optional route seed.", "HCF-SingleWork", "act", "act.txt", 1000, true}
    };
    return list;
}
inline int moduleIndex(const std::string& id) {
    for (std::size_t i = 0; i < modules().size(); ++i) if (modules()[i].id == id) return static_cast<int>(i);
    throw std::runtime_error("Unknown module: " + id);
}
inline std::string json(const Json::Value& value) {
    Json::StreamWriterBuilder writer; writer["indentation"] = "";
    return Json::writeString(writer, value);
}
inline Json::Value parse(const std::string& text) {
    Json::CharReaderBuilder reader; Json::CharReaderBuilder::strictMode(&reader.settings_);
    reader["allowComments"] = false; reader["allowTrailingCommas"] = false;
    Json::Value result; std::string error; std::istringstream stream(text);
    if (!Json::parseFromStream(reader, stream, &result, &error)) throw std::runtime_error("Invalid JSON: " + error);
    return result;
}
inline std::string clean(std::string content) {
    if (content.compare(0, 3, "\xef\xbb\xbf") == 0) content.erase(0, 3);
    const auto start = content.find_first_not_of(" \t\r\n");
    return start == std::string::npos ? "" : content.substr(start);
}
inline std::vector<Json::Value> reportSections(const std::string& content, const std::string& header) {
    std::vector<Json::Value> sections;
    std::istringstream stream(content); std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line != header) continue;
        while (std::getline(stream, line) && clean(line).empty()) {}
        sections.push_back(parse(line));
    }
    return sections;
}
struct Data {
    std::string path, contents;
    Json::Value document, original;
    int solution = 0, solutionCount = 1;
    bool realGuids = false;
    std::map<std::string, std::string> originalKeys;
    std::map<std::string, std::string> originalFolders;
};
inline Data loadData(const std::string& path, int solution = 0) {
    Data data; data.path = fs::absolute(path); data.contents = fs::read(data.path);
    std::string content = clean(data.contents);
    const auto plans = reportSections(content, "Plan JSON:");
    const auto sections = plans.empty() ? reportSections(content, "Bookmarks JSON:") : plans;
    if (sections.empty() && solution != 0) throw std::runtime_error("Solution index is out of range.");
    if (!sections.empty()) {
        if (solution < 0 || solution >= static_cast<int>(sections.size())) throw std::runtime_error("Solution index is out of range.");
        data.solutionCount = static_cast<int>(sections.size()); data.solution = solution;
        content = json(sections[solution]);
    }
    data.document = fanfield::inspectContent(content);
    if (data.document["portals"].empty()) throw std::runtime_error("The selected input/solution contains no Portal data.");
    data.realGuids = data.document["inputFormat"].asString() == "bookmarks";
    const auto& source = data.document["sourcePlan"];
    if (source.isObject()) {
        std::map<std::string,Json::Value> byRef;
        for(const auto& p:data.document["portals"]) byRef[p["ref"].asString()]=p;
        if(source["hcfLabels"].isObject()) for(const auto& label:source["hcfLabels"].getMemberNames()) {
            const std::string ref=source["hcfLabels"][label].asString();
            if(!byRef.count(ref)) throw std::runtime_error("HCF structure references an unknown Portal.");
            Json::Value p;p["guid"]=ref;p["label"]=byRef[ref]["name"];p["latlng"]=byRef[ref]["latlng"];
            data.original["portals"][label.substr(0,1)]["bkmrk"][label]=p;
        }
    } else if(data.realGuids) data.original=parse(content);
    if(data.original["portals"].isObject()) for (const auto& folder : data.original["portals"].getMemberNames()) {
        const auto& entries = data.original["portals"][folder]["bkmrk"];
        if(!entries.isObject()) continue;
        for (const auto& key : entries.getMemberNames()) {
            const std::string guid = entries[key]["guid"].asString();
            if (data.originalKeys.count(guid)) throw std::runtime_error("A Portal occurs in multiple folders; use one unambiguous group per Portal.");
            data.originalKeys[guid] = key; data.originalFolders[guid] = folder;
        }
    }
    return data;
}
inline std::vector<int> initialRoles(const Data& data, const Module& module) {
    std::vector<int> roles(data.document["portals"].size(), 0);
    const auto& source=data.document["sourcePlan"];
    if(source["module"].asString()==module.id && source["settings"]["roles"].size()==roles.size()) {for(std::size_t i=0;i<roles.size();++i) roles[i]=source["settings"]["roles"][static_cast<Json::ArrayIndex>(i)].asInt();return roles;}
    std::vector<std::pair<std::string, int>> base;
    for (const auto& p : data.document["portals"]) {
        const int id = p["id"].asInt(); const std::string guid = p["ref"].asString();
        const auto folder = data.originalFolders.find(guid);
        if (folder == data.originalFolders.end()) continue;
        if (module.id == "baf" && folder->second == "idA") base.push_back({data.originalKeys.at(guid), id});
        if (module.id == "mult") roles[id] = folder->second == "idA" ? 1 : folder->second == "idB" ? 2 : 0;
        if (module.id == "morekeys" && folder->second == "idMoreKeys") roles[id] = 3;
    }
    std::sort(base.begin(), base.end());
    if (base.size() >= 2) { roles[base[0].second] = 1; roles[base[1].second] = 2; }
    return roles;
}
struct Settings { int layers = 3, startId = -1; std::string route; };
inline std::string resource(const std::string& bin, const std::string& folder, const std::string& name) {
    for (const auto& directory : {bin, fs::join(bin, folder), fs::join(fs::parent(bin), folder), fs::parent(bin), fs::join(fs::parent(bin), "src")}) {
        const std::string path = fs::join(directory, name);
        if (fs::exists(path) && !fs::directory(path)) return fs::absolute(path);
    }
    throw std::runtime_error("Missing " + name + "; build/install all project tools beside this TUI.");
}
inline std::string executable(const std::string& bin, const Module& module) {
#ifdef _WIN32
    return resource(bin, module.folder, module.executable + "-engine.exe");
#else
    return resource(bin, module.folder, module.executable + "-engine");
#endif
}
using Parents = std::map<std::string, std::array<std::string, 3>>;
inline Parents labelParents(const std::string& label) {
    Parents parents; parents["A1"] = {{"", "", ""}}; parents["A2"] = parents["A3"] = parents["A1"];
    std::istringstream stream(label); int layers;
    if (!(stream >> layers) || layers != 7) throw std::runtime_error("Invalid LABEL resource.");
    std::string a,b,c,d;
    while (stream >> a >> b >> c >> d) {
        if (!parents.count(b) || !parents.count(c) || !parents.count(d) || parents.count(a)) throw std::runtime_error("Invalid LABEL hierarchy.");
        parents[a] = {{b,c,d}};
    }
    if (parents.size() != 367) throw std::runtime_error("Incomplete LABEL resource.");
    return parents;
}
inline Json::Value makeBookmarks(const Data& data, const Module& module, const std::vector<int>& roles) {
    Json::Value result(Json::objectValue);
    for (const auto& name : {"idA", "idB", "idMoreKeys", "idOthers"}) {
        result["portals"][name]["label"] = name;
        result["portals"][name]["state"] = 0;
        result["portals"][name]["bkmrk"] = Json::Value(Json::objectValue);
    }
    std::vector<Json::Value> portals;
    for (const auto& p : data.document["portals"]) portals.push_back(p);
    if (module.id == "baf") std::stable_sort(portals.begin(), portals.end(), [&](const Json::Value& a, const Json::Value& b) {
        const int ra = roles[a["id"].asInt()], rb = roles[b["id"].asInt()];
        return (ra ? ra : 3) < (rb ? rb : 3);
    });
    int number = 0;
    for (const auto& p : portals) {
        const int id = p["id"].asInt(), role = roles[id];
        std::string folder = "idOthers";
        if (module.id == "baf") folder = "idA";
        else if (module.id == "mult") folder = role == 1 ? "idA" : role == 2 ? "idB" : "idOthers";
        else if (module.id == "morekeys" && role == 3) folder = "idMoreKeys";
        std::ostringstream key; key << std::setw(6) << std::setfill('0') << number++;
        Json::Value portal; portal["guid"] = p["ref"]; portal["label"] = p["name"]; portal["latlng"] = p["latlng"];
        result["portals"][folder]["bkmrk"][key.str()] = portal;
    }
    return result;
}
struct Prepared {
    std::string input,label,executable;
    Json::Value drawings,bookmarks,routeSeed;
    bool direct=false;
};
inline Prepared prepare(const Data& data, const Module& module, const std::vector<int>& roles, const Settings& settings, const std::string& bin) {
    if (fs::read(data.path) != data.contents) throw std::runtime_error("Input changed on disk. Reopen it before running.");
    const auto& portals=data.document["portals"];
    const int count=static_cast<int>(portals.size());
    if(count<3 || count>module.limit) throw std::runtime_error("This module needs 3-"+std::to_string(module.limit)+" distinct Portals.");
    if(roles.size()!=portals.size()) throw std::runtime_error("Reopen the input to reset Portal groups.");
    if(settings.startId< -1 || settings.startId>=count) throw std::runtime_error("Walking start ID is out of range.");
    std::set<std::pair<double,double>> coordinates;
    for(const auto& p:portals) if(!coordinates.insert({p["lat"].asDouble(),p["lng"].asDouble()}).second) throw std::runtime_error("Duplicate Portal coordinates.");
    const int a=static_cast<int>(std::count(roles.begin(),roles.end(),1)),b=static_cast<int>(std::count(roles.begin(),roles.end(),2));
    if(module.id=="baf" && (a!=1 || b!=1)) throw std::runtime_error("BAF requires one base endpoint marked 1 and one marked 2.");
    if(module.id=="mult" && (!a || !b || a+b==count)) throw std::runtime_error("MultField requires group A, group B and at least one candidate.");
    if(module.id=="morekeys" && std::count(roles.begin(),roles.end(),3)==0) throw std::runtime_error("Mark at least one MoreKeys Portal with Space.");
    Prepared prepared;
    std::map<std::string,Json::Value> byRef;
    for(const auto& p:portals) byRef[p["ref"].asString()]=p;
    const auto append=[&](const std::string& x,const std::string& y) {
        if(!byRef.count(x) || !byRef.count(y)) throw std::runtime_error("Plan references an unknown Portal.");
        Json::Value line;line["type"]="polyline";
        for(const auto& ref:{x,y}) {Json::Value point;point["lat"]=byRef[ref]["lat"];point["lng"]=byRef[ref]["lng"];line["latLngs"].append(point);}
        prepared.drawings.append(line);
    };
    const bool conversion=module.id=="single" || module.id=="reswue";
    const auto& source=data.document["sourcePlan"];
    if(module.id=="single" && source["steps"].isArray()) {
        for(const auto& step:source["steps"]) append(step["from"].asString(),step["to"].asString());
        for(const auto& step:source["existingLinks"]) append(step["from"].asString(),step["to"].asString());
        prepared.direct=true;prepared.bookmarks=data.original;
    } else if(conversion && !data.originalKeys.empty()) {
        std::map<std::string,std::string> labels;
        for(const auto& entry:data.originalKeys) labels[entry.second]=entry.first;
        if(labels.count("A1") && labels.count("A2") && labels.count("A3")) {
            prepared.label=fs::read(resource(bin,"","LABEL"));const auto parents=labelParents(prepared.label);
            for(const auto& entry:labels) {
                if(!parents.count(entry.first)) throw std::runtime_error("Unknown HCF structural label: "+entry.first);
                for(const auto& parent:parents.at(entry.first)) if(!parent.empty()) {
                    if(!labels.count(parent)) throw std::runtime_error("Missing HCF parent "+parent+" for "+entry.first);
                    append(entry.second,labels[parent]);
                }
            }
            append(labels["A1"],labels["A2"]);append(labels["A2"],labels["A3"]);append(labels["A3"],labels["A1"]);
            prepared.direct=true;prepared.bookmarks=data.original;
        }
    }
    if(!prepared.direct) {
        const Module& engine=conversion ? modules()[moduleIndex("hcf")]:module;
        if(engine.id=="hcf" || engine.id=="morekeys") {
            if(settings.layers<3 || settings.layers>7) throw std::runtime_error("HCF level must be 3-7.");
            int minimum=1;for(int i=1;i<settings.layers;++i) minimum*=3;minimum=(minimum+5)/2;
            if(count<minimum) throw std::runtime_error("Level "+std::to_string(settings.layers)+" needs at least "+std::to_string(minimum)+" Portals.");
        }
        prepared.executable=executable(bin,engine);
        if(engine.labels) {prepared.label=fs::read(resource(bin,"","LABEL"));labelParents(prepared.label);}
        prepared.input=json(makeBookmarks(data,engine,roles));
    }
    if(!settings.route.empty()) {
        const auto route=parse(clean(fs::read(settings.route)));
        if(!route.isArray() || route.size()!=1 || !route[0]["latLngs"].isArray()) throw std::runtime_error("Route seed must contain one DrawTools polyline.");
        std::set<int> seen;
        for(const auto& point:route[0]["latLngs"]) {
            if(!point["lat"].isNumeric() || !point["lng"].isNumeric()) throw std::runtime_error("Route coordinates must be numeric.");
            int found=-1;
            for(const auto& p:portals) if(std::abs(p["lat"].asDouble()-point["lat"].asDouble())<1e-7 && std::abs(p["lng"].asDouble()-point["lng"].asDouble())<1e-7) {
                if(found>=0) throw std::runtime_error("Route seed has an ambiguous Portal.");found=p["id"].asInt();
            }
            if(found<0) throw std::runtime_error("Route seed contains an unknown Portal.");
            if(!seen.insert(found).second) throw std::runtime_error("Route seed has a repeated Portal.");
            prepared.routeSeed.append(found);
        }
    }
    return prepared;
}
inline std::string newDirectory(const std::string& output, const std::string& module) {
    fs::makeDirectories(output);
    for (int number=1; number<1000000; ++number) {
        std::ostringstream name; name << module << '-' << std::setw(4) << std::setfill('0') << number;
        const std::string directory = fs::join(output, name.str());
#ifdef _WIN32
        if (CreateDirectoryW(fs::wide(directory).c_str(), nullptr)) return directory;
        if (GetLastError() != ERROR_ALREADY_EXISTS) throw std::runtime_error("Cannot create task directory: " + directory);
#else
        if (!mkdir(directory.c_str(), 0777)) return directory;
        if (errno != EEXIST) throw std::runtime_error("Cannot create task directory: " + directory);
#endif
    }
    throw std::runtime_error("Too many task directories.");
}
struct Task {
    ProcessJob process;
    Module module;
    std::string directory,log,work,bin;
    std::vector<std::string> outputs;
    bool realGuids=false,finished=false,failed=false,planning=false;
    std::string message;
    Json::Value payload,bestResult;
    void startPlanner() {
        fs::write(fs::join(work,"execution-request.json"),json(payload));
        log=fs::join(directory,"planner-log.txt");
#ifdef _WIN32
        const auto engine=resource(bin,"","execution-worker.exe");
#else
        const auto engine=resource(bin,"","execution-worker");
#endif
        process.start(engine,work,fs::join(directory,"controls.txt"),log);planning=true;
        message="Optimizing execution and walking route: "+module.title;
    }
    void start(const Data& data,const Module& selected,const std::vector<int>& roles,const Settings& settings,const std::string& binaries,const std::string& output) {
        if(process.running) throw std::runtime_error("Cancel the current task before starting another.");
        const Prepared prepared=prepare(data,selected,roles,settings,binaries);
#ifdef _WIN32
        resource(binaries,"","execution-worker.exe");
#else
        resource(binaries,"","execution-worker");
#endif
        module=selected;bin=binaries;realGuids=data.realGuids;finished=failed=planning=false;outputs.clear();bestResult=Json::Value();
        directory=newDirectory(fs::absolute(output),module.id);work=fs::join(directory,"work");fs::makeDirectories(work);
        const auto controls=fs::join(directory,"controls.txt");fs::write(controls,"\n\n"+std::to_string(settings.layers)+"\n");
        payload=Json::Value();payload["module"]=module.id;payload["document"]=data.document;payload["startId"]=settings.startId;payload["routeSeed"]=prepared.routeSeed;payload["outputDirectory"]=directory;
        payload["settings"]["layers"]=settings.layers;payload["settings"]["startId"]=settings.startId;for(int role:roles) payload["settings"]["roles"].append(role);
        payload["sourcePaths"].append(data.path);if(!settings.route.empty()) payload["sourcePaths"].append(settings.route);
        payload["rawResult"]=selected.id=="single" || selected.id=="reswue" ? "result.txt":selected.result;
        Json::Value request;request["module"]=module.id;request["input"]=data.path;request["solution"]=data.solution+1;request["layers"]=settings.layers;request["startId"]=settings.startId;request["route"]=settings.route;request["realGuids"]=realGuids;
        for(int role:roles) request["roles"].append(role);
        fs::write(fs::join(directory,"request.json"),json(request));
        if(prepared.direct) {payload["drawings"]=prepared.drawings;payload["bookmarks"]=prepared.bookmarks;startPlanner();}
        else {
            fs::write(fs::join(work,"portal.txt"),prepared.input);
            if(!prepared.label.empty()) fs::write(fs::join(directory,"LABEL"),prepared.label);
            log=fs::join(directory,"log.txt");process.start(prepared.executable,work,controls,log);message="Running "+module.title;
        }
    }
    void finish() {
        finished=true;
        if(process.cancelled || process.exitCode!=0) {failed=true;message=process.cancelled ? "Task cancelled; partial files kept in "+directory : "Module/planner failed (exit "+std::to_string(process.exitCode)+"). See "+log;return;}
        try {
            const auto completed=parse(fs::read(fs::join(work,"execution-result.json")));bestResult=completed["result"];
            for(const auto& file:completed["files"]) outputs.push_back(file.asString());
            outputs.push_back("planner-log.txt");if(fs::exists(fs::join(directory,"log.txt"))) outputs.push_back("log.txt");outputs.push_back("request.json");
            const auto& walking=bestResult["plan"]["walkingRoute"];
            message="DONE: walk "+std::to_string(walking["distanceKm"].asDouble())+" km; files in "+directory;
        } catch(const std::exception& error) {failed=true;message=error.what();}
    }
    bool poll() {
        if(!process.poll()) return false;
        if(process.cancelled || process.exitCode!=0 || planning) {finish();return true;}
        try {startPlanner();return true;} catch(const std::exception& error) {finished=failed=true;message=error.what();return true;}
    }
    void cancel() {process.cancel();if(!finished) finish();}
};
}
#endif
