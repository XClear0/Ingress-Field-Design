#include "module-jobs.h"
#include <iostream>

namespace {
const std::vector<std::string> standardFiles={"fan-result.txt","agent_assignments.txt","agent_1_assignment.txt","agent_assignments.csv","walking-route.txt","walking-route.csv","walking-route.drawtools.json"};
std::string fingerprint(const Json::Value& drawings) {
    std::set<std::string> edges;
    for(const auto& line:drawings) {
        const auto& points=line["latLngs"];
        for(Json::ArrayIndex i=1;i<points.size();++i) {auto a=ifd::json(points[i-1]),b=ifd::json(points[i]);if(a>b) std::swap(a,b);edges.insert(a+"|"+b);}
    }
    std::string result;for(const auto& e:edges) result+=e+'\n';return result;
}
Json::Value reswue(const Json::Value& plan) {
    Json::Value result;result["available"]=true;result["Portals"]=Json::Value(Json::arrayValue);result["Links"]=Json::Value(Json::arrayValue);
    std::map<std::string,Json::Value> portals;std::map<std::string,int> levels;std::map<std::string,std::string> labels;
    std::map<std::string,std::pair<std::string,std::string>> coordinates;
    for(const auto& p:plan["portals"]) portals[p["ref"].asString()]=p;
    for(const auto& label:plan["hcfLabels"].getMemberNames()) {
        const auto ref=plan["hcfLabels"][label].asString();const auto& p=portals.at(ref);levels[ref]=label[0]-'A'+1;labels[ref]=label;
        Json::Value entry;entry["id"]=std::to_string(p["number"].asInt()+1);entry["guid"]=p["guid"];entry["ref"]=ref;entry["type"]="group"+std::string(1,'a'+levels[ref]-1);entry["nodeName"]=p["name"];
        const auto separator=p["latlng"].asString().find(',');const auto text=p["latlng"].asString();coordinates[ref]={text.substr(0,separator),text.substr(separator+1)};
        entry["lat"]=coordinates[ref].first;entry["lng"]=coordinates[ref].second;result["Portals"].append(entry);
        if(p["guid"].isNull() || levels[ref]>6) result["available"]=false;
    }
    const auto stage=[&](const std::string& a,const std::string& b) {
        const int x=levels[a],y=levels[b];
        if((x==5 && y==6)||(x==4 && (y==5 || y==6 || y==2))) return 1;
        if(x==3 && (y==4 || y==5 || y==6 || y==2)) return 2;
        if(x==2 && (y==5 || y==6)) return 3;
        if(x==1 && y>=1 && y<=6) return 4;
        return 0;
    };
    Json::Value links=plan["existingLinks"];for(const auto& link:plan["steps"]) links.append(link);
    for(const auto& link:links) {
        std::string a=link["from"].asString(),b=link["to"].asString();if(!levels.count(a) || !levels.count(b)) continue;
        if(levels[a]==1 && levels[b]==1 && (labels[a]=="A1" && labels[b]=="A3" || labels[a]=="A2" && labels[b]=="A1" || labels[a]=="A3" && labels[b]=="A2")) std::swap(a,b);
        int step=stage(a,b);if(!step) {std::swap(a,b);step=stage(a,b);}
        Json::Value entry;entry["id"]=std::to_string(result["Links"].size()+1);entry["portal1"]=std::to_string(portals[a]["number"].asInt()+1);entry["portal2"]=std::to_string(portals[b]["number"].asInt()+1);entry["portal1Guid"]=portals[a]["guid"];entry["portal2Guid"]=portals[b]["guid"];entry["stage"]=step;entry["type"]=step ? "group"+std::string(1,'a'+step-1):"unsupported";
        entry["portal1Lat"]=coordinates[a].first;entry["portal1Lng"]=coordinates[a].second;entry["portal2Lat"]=coordinates[b].first;entry["portal2Lng"]=coordinates[b].second;result["Links"].append(entry);
        if(!step) result["available"]=false;
    }
    result["note"]="Use fan-result.txt and Overlay files for the optimized execution. Legacy RESWUE readiness requires real GUIDs and levels A-F.";
    return result;
}
}

int main() {
    try {
        const auto request=ifd::parse(ifd::fs::read("execution-request.json"));
        const auto directory=request["outputDirectory"].asString(),module=request["module"].asString();
        std::vector<Json::Value> drawings,bookmarks;
        if(request["drawings"].isArray()) {drawings.push_back(request["drawings"]);bookmarks.push_back(request["bookmarks"]);}
        else {const auto raw=ifd::fs::read(request["rawResult"].asString());drawings=ifd::reportSections(raw,"DrawTools JSON:");bookmarks=ifd::reportSections(raw,"Bookmarks JSON:");}
        if(drawings.empty()) throw std::runtime_error("No layout solutions found for the selected settings.");
        Json::Value best,completed;double bestDistance=1e100;long long bestAP=-1;
        std::set<std::string> seen;int accepted=0,rejected=0;std::string firstError;
        for(std::size_t i=0;i<drawings.size();++i) {
            if(!seen.insert(fingerprint(drawings[i])).second) continue;
            try {
                auto result=fanfield::planGeometry(request["document"],drawings[i],i<bookmarks.size() ? bookmarks[i]:Json::Value(),module,request["startId"].asInt(),request["routeSeed"]);
                auto& plan=result["plan"];plan["sourcePaths"]=request["sourcePaths"];plan["sourceCandidate"]=static_cast<int>(i)+1;
                plan["settings"]=request["settings"];
                if(!request["drawings"].isArray() && (module=="hcf" || module=="morekeys" || module=="reswue" || module=="single")) {
                    int required=1;for(int level=1;level<request["settings"]["layers"].asInt();++level) required*=3;required=(required+5)/2;
                    if(static_cast<int>(plan["hcfLabels"].size())!=required || !plan["hcfLabels"].isMember("A1") || !plan["hcfLabels"].isMember("A2") || !plan["hcfLabels"].isMember("A3")) throw std::runtime_error("The HCF generator returned an incomplete structural layout.");
                }
                const std::string sub="solution-"+std::to_string(++accepted),folder=ifd::fs::join(directory,sub);ifd::fs::makeDirectories(folder);
                fanfield::exportPlan(result,ifd::fs::join(folder,"fan-result.txt"));for(const auto& name:standardFiles) completed["files"].append(sub+"/"+name);
                ifd::fs::write(ifd::fs::join(directory,sub+".drawtools.json"),ifd::json(result["drawtools"]));
                if(plan["bookmarksAvailable"].asBool()) ifd::fs::write(ifd::fs::join(directory,sub+".bookmarks.json"),ifd::json(result["bookmarks"]));
                const double distance=plan["walkingRoute"]["distanceKm"].asDouble();const auto ap=plan["ap"].asInt64();
                if(distance<bestDistance-1e-9 || (std::abs(distance-bestDistance)<=1e-9 && ap>bestAP)) {best=result;bestAP=ap;bestDistance=distance;}
                std::cout<<"Candidate "<<i+1<<": "<<ap<<" AP, walk "<<distance<<" km\n"<<std::flush;
            } catch(const std::exception& error) {++rejected;if(firstError.empty()) firstError=error.what();std::cout<<"Candidate "<<i+1<<" rejected: "<<error.what()<<'\n'<<std::flush;}
        }
        if(best.isNull()) throw std::runtime_error("No executable candidate. "+firstError);
        best["plan"]["candidateSelection"]="shortest_estimated_walk_after_layout_constraints";best["plan"]["acceptedCandidates"]=accepted;best["plan"]["rejectedCandidates"]=rejected;
        fanfield::exportPlan(best,ifd::fs::join(directory,"fan-result.txt"));
        Json::Value files(Json::arrayValue);for(const auto& name:standardFiles) files.append(name);for(const auto& name:completed["files"]) files.append(name);
        if(module=="reswue") {auto value=reswue(best["plan"]);ifd::fs::write(ifd::fs::join(directory,"reswue.json"),ifd::json(value));files.append("reswue.json");}
        if(module=="single") {
            std::ostringstream actions;actions<<"Visit\tPortal\tKeys to farm\tOutLinks\tLink steps\n";
            for(const auto& visit:best["plan"]["walkingRoute"]["visits"]) {actions<<visit["visit"].asInt()<<'\t'<<visit["name"].asString()<<'\t'<<visit["keysToFarm"].asInt()<<'\t'<<visit["linkSteps"].size()<<'\t';for(const auto& step:visit["linkSteps"]) actions<<step.asInt()<<' ';actions<<'\n';}
            ifd::fs::write(ifd::fs::join(directory,"act.txt"),actions.str());files.append("act.txt");
        }
        completed["result"]=best;completed["files"]=files;ifd::fs::write("execution-result.json",ifd::json(completed));
        std::cout<<"Execution and walking optimization complete.\n";return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
