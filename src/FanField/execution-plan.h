#ifndef IFD_EXECUTION_PLAN_H
#define IFD_EXECUTION_PLAN_H
// Private common execution and walking planner. Included after fan-ap.h.
struct ExecutionGeometry {
    const Input& input;
    int n, anchor;
    std::vector<Point> points;
    std::vector<int> rank;
    std::vector<bool> boundary, active;
    std::vector<Edge> edges;
    Graph graph;
    double turn(int a,int b,int c) const {
        return (points[b].x-points[a].x)*(points[c].y-points[a].y)-(points[b].y-points[a].y)*(points[c].x-points[a].x);
    }
    double distanceSquared(Edge e) const { const double x=points[e.first].x-points[e.second].x,y=points[e.first].y-points[e.second].y; return x*x+y*y; }
    double distanceMeters(Edge e) const {
        const Vector& a=input.portals[e.first].position; const Vector& b=input.portals[e.second].position;
        return earthRadiusKm*1000*std::atan2(length(cross(a,b)),dot(a,b));
    }
    bool inside(const Triangle& t,int p) const {
        const double a=turn(t[0],t[1],p),b=turn(t[1],t[2],p),c=turn(t[2],t[0],p);
        return (a>geometryEpsilon && b>geometryEpsilon && c>geometryEpsilon)||(a< -geometryEpsilon && b< -geometryEpsilon && c< -geometryEpsilon);
    }
    bool spoke(Edge) const { return false; }
    bool required(Edge) const { return true; }
    bool crosses(Edge a,Edge b) const {
        if(a.first==b.first || a.first==b.second || a.second==b.first || a.second==b.second) return false;
        const double c=turn(a.first,a.second,b.first),d=turn(a.first,a.second,b.second),e=turn(b.first,b.second,a.first),f=turn(b.first,b.second,a.second);
        return ((c>geometryEpsilon && d< -geometryEpsilon)||(d>geometryEpsilon && c< -geometryEpsilon)) && ((e>geometryEpsilon && f< -geometryEpsilon)||(f>geometryEpsilon && e< -geometryEpsilon));
    }
    std::vector<Triangle> triangles(const Graph& g) const {
        std::vector<Triangle> result;
        for(int a=0;a<n;++a) for(int b:g.neighbors[a]) if(b>a && g.has(a,b)) g.common(a,b,[&](int c){if(c>b && std::abs(turn(a,b,c))>geometryEpsilon) result.push_back({{a,b,c}});});
        return result;
    }
    ExecutionGeometry(const Input& data,const std::vector<Edge>& links):input(data),n(static_cast<int>(data.portals.size())),anchor(0),points(n),rank(n),boundary(n,false),active(n,false),edges(links),graph(n) {
        if(edges.empty()) throw std::runtime_error("The selected layout contains no links.");
        Vector center={0,0,0};
        for(auto e:edges) { active[e.first]=active[e.second]=true; graph.add(e.first,e.second); }
        std::vector<int> sorted;
        for(int p=0;p<n;++p) {rank[p]=p;if(active[p]) {sorted.push_back(p);center.x+=data.portals[p].position.x;center.y+=data.portals[p].position.y;center.z+=data.portals[p].position.z;}}
        anchor=sorted.front();
        const auto fits=[&](const Vector& c){for(int p:sorted) if(dot(c,data.portals[p].position)<=epsilon) return false;return true;};
        bool knownCenter=false;
        for(int p:sorted) if(data.portals[p].guid==data.anchorGuid && fits(data.portals[p].position)) {center=data.portals[p].position;knownCenter=true;break;}
        if(!knownCenter) {
            const double count=static_cast<double>(sorted.size());center.x/=count;center.y/=count;center.z/=count;
            // Move toward the minimum-norm point of the convex hull when a
            // heavily clustered mean would exclude an otherwise valid point.
            for(int iteration=0;iteration<20000 && !fits(center);++iteration) {
                int worst=sorted.front();for(int p:sorted) if(dot(center,data.portals[p].position)<dot(center,data.portals[worst].position)) worst=p;
                const auto v=data.portals[worst].position;const Vector delta={v.x-center.x,v.y-center.y,v.z-center.z};
                const double denominator=dot(delta,delta);if(denominator<=epsilon*epsilon) break;
                const double alpha=std::max(0.,std::min(1.,-dot(center,delta)/denominator));
                center.x+=alpha*delta.x;center.y+=alpha*delta.y;center.z+=alpha*delta.z;
            }
        }
        const double magnitude=length(center);
        if(magnitude<epsilon) throw std::runtime_error("Layout does not fit an open hemisphere.");
        center.x/=magnitude;center.y/=magnitude;center.z/=magnitude;
        if(!fits(center)) throw std::runtime_error("Cannot find a stable open-hemisphere projection for this layout.");
        const double lng=std::atan2(center.y,center.x),lat=std::asin(center.z);
        const Vector east={-std::sin(lng),std::cos(lng),0},north={-std::sin(lat)*std::cos(lng),-std::sin(lat)*std::sin(lng),std::cos(lat)};
        double scale=0;
        for(int p=0;p<n;++p) {
            const auto& v=data.portals[p].position; const double cosine=dot(center,v);
            if(active[p] && cosine<=epsilon) throw std::runtime_error("Layout does not fit an open hemisphere.");
            points[p]=cosine>epsilon ? Point{dot(v,east)/cosine,dot(v,north)/cosine} : Point{1e12+double(p),1e12};
            if(active[p]) scale=std::max(scale,std::hypot(points[p].x,points[p].y));
        }
        if(scale<=epsilon) throw std::runtime_error("Coincident layout endpoints.");
        for(auto& p:points) {p.x/=scale;p.y/=scale;}
        for(std::size_t i=0;i<edges.size();++i) {
            const Edge e=edges[i];
            for(std::size_t j=0;j<i;++j) if(crosses(e,edges[j])) throw std::runtime_error("Layout/retained links cross; this candidate cannot be executed.");
            for(int p:sorted) if(p!=e.first && p!=e.second && std::abs(turn(e.first,e.second,p))<=geometryEpsilon) {
                const auto a=points[e.first],b=points[e.second],c=points[p];
                if((c.x-a.x)*(c.x-b.x)+(c.y-a.y)*(c.y-b.y)< -geometryEpsilon) throw std::runtime_error("A layout link passes through a selected Portal.");
            }
        }
        std::sort(sorted.begin(),sorted.end(),[&](int a,int b){return points[a].x!=points[b].x ? points[a].x<points[b].x : points[a].y<points[b].y;});
        std::vector<int> hull;
        for(int p:sorted) {while(hull.size()>1 && turn(hull[hull.size()-2],hull.back(),p)<=geometryEpsilon) hull.pop_back();hull.push_back(p);}
        const auto lower=hull.size();
        for(int i=static_cast<int>(sorted.size())-2;i>=0;--i) {const int p=sorted[i];while(hull.size()>lower && turn(hull[hull.size()-2],hull.back(),p)<=geometryEpsilon) hull.pop_back();hull.push_back(p);}
        for(int p:hull) boundary[p]=true;
        std::vector<int> outgoing(n,0);
        for(auto e:data.existingLinks) if(++outgoing[e.first]>(data.portals[e.first].sbul ? 24:8)) throw std::runtime_error("Retained outgoing capacity exceeded.");
    }
};

struct WalkMetric {
    int n;
    std::vector<double> matrix;
    explicit WalkMetric(const Input& input):n(static_cast<int>(input.portals.size())),matrix(n*n,0) {
        for(int a=0;a<n;++a) for(int b=0;b<a;++b) {const auto x=input.portals[a].position,y=input.portals[b].position;matrix[a*n+b]=matrix[b*n+a]=earthRadiusKm*std::atan2(length(cross(x,y)),dot(x,y));}
    }
    double operator()(int a,int b) const {return a<0 || b<0 ? 0:matrix[a*n+b];}
};
double walkCost(const WalkMetric& metric,const std::vector<int>& route,int start,int end) {
    double cost=0; int previous=start;
    for(int p:route) {cost+=metric(previous,p);previous=p;}
    return cost+metric(previous,end);
}
std::vector<int> farmOrder(const WalkMetric& metric,const std::vector<int>& farms,int start,int end) {
    const int count=static_cast<int>(farms.size());
    if(!count) return {};
    if(count<=12) {
        const int masks=1<<count; const double infinity=1e100;
        std::vector<double> dp(masks*count,infinity); std::vector<int> parent(masks*count,-1);
        for(int i=0;i<count;++i) dp[(1<<i)*count+i]=metric(start,farms[i]);
        for(int mask=1;mask<masks;++mask) for(int last=0;last<count;++last) if(mask&(1<<last)) {
            const double value=dp[mask*count+last];
            for(int next=0;next<count;++next) if(!(mask&(1<<next))) {
                const int index=(mask|(1<<next))*count+next; const double candidate=value+metric(farms[last],farms[next]);
                if(candidate<dp[index]-1e-12) {dp[index]=candidate;parent[index]=last;}
            }
        }
        int last=0; for(int i=1;i<count;++i) if(dp[(masks-1)*count+i]+metric(farms[i],end)<dp[(masks-1)*count+last]+metric(farms[last],end)) last=i;
        std::vector<int> result; int mask=masks-1;
        while(mask) {result.push_back(farms[last]);const int previous=parent[mask*count+last];mask^=1<<last;last=previous;}
        std::reverse(result.begin(),result.end());return result;
    }
    std::vector<int> best; double bestCost=1e100;
    const int attempts=count<=120 ? 8:3;
    for(int trial=0;trial<attempts;++trial) {
        std::vector<int> remaining=farms,route; int current=start;
        while(!remaining.empty()) {
            int chosen=0;
            if(current<0 && route.empty()) chosen=trial*count/attempts;
            else for(int i=1;i<static_cast<int>(remaining.size());++i) if(metric(current,remaining[i])<metric(current,remaining[chosen])) chosen=i;
            current=remaining[chosen];route.push_back(current);remaining.erase(remaining.begin()+chosen);
        }
        for(int pass=0;pass<(count<=120 ? 8:3);++pass) {
            bool improved=false;
            for(int a=0;a<count-1;++a) for(int b=a+1;b<count;++b) {
                const int before=a ? route[a-1]:start,after=b+1<count ? route[b+1]:end;
                const double delta=metric(before,route[b])+metric(route[a],after)-metric(before,route[a])-metric(route[b],after);
                if(delta< -1e-9) {std::reverse(route.begin()+a,route.begin()+b+1);improved=true;}
            }
            if(!improved) break;
        }
        const double cost=walkCost(metric,route,start,end);
        if(cost<bestCost) {bestCost=cost;best=route;}
    }
    return best;
}
struct WalkingResult {
    std::vector<int> permutation,farms,farmKeys;
    std::vector<int> baselineRoute;
    double baseline=0,distance=0;
    int start=-1,candidates=0;
};
WalkingResult optimizeWalking(const ExecutionGeometry& geometry,Fan& execution,int requestedStart,const Json::Value& seed=Json::Value()) {
    const int size=static_cast<int>(execution.order.size()),n=geometry.n;
    if(requestedStart< -1 || requestedStart>=n) throw std::runtime_error("Walking start ID is out of range.");
    WalkingResult result;result.start=requestedStart;result.permutation.resize(size);std::iota(result.permutation.begin(),result.permutation.end(),0);
    result.farmKeys.assign(n,0);
    for(int i=0;i<size;++i) ++result.farmKeys[execution.order[i].first==execution.origins[i] ? execution.order[i].second:execution.order[i].first];
    std::vector<int> farms;
    for(int p=0;p<n;++p) {result.farmKeys[p]=std::max(0,result.farmKeys[p]-geometry.input.portals[p].keys);if(result.farmKeys[p]) farms.push_back(p);}
    std::vector<int> sourceFarms;std::map<std::string,int> refs;
    for(const auto& p:geometry.input.portals) refs[p.guid]=p.inputId;
    for(const auto& visit:geometry.input.sourcePlan["walkingRoute"]["visits"]) if(visit["keysToFarm"].asInt()>0 && refs.count(visit["portal"].asString())) sourceFarms.push_back(refs[visit["portal"].asString()]);
    auto sortedSource=sourceFarms;std::sort(sortedSource.begin(),sortedSource.end());if(sortedSource!=farms) sourceFarms.clear();
    WalkMetric metric(geometry.input);
    std::map<int,std::vector<int>> farmCache;
    const auto cost=[&](const std::vector<int>& permutation) {
        const int first=size ? execution.origins[permutation.front()]:-1;
        if(!farmCache.count(first)) {
            farmCache[first]=farmOrder(metric,farms,requestedStart,first);
            if(!sourceFarms.empty() && walkCost(metric,sourceFarms,requestedStart,first)<walkCost(metric,farmCache[first],requestedStart,first)) farmCache[first]=sourceFarms;
        }
        double total=walkCost(metric,farmCache[first],requestedStart,first);
        for(int i=1;i<size;++i) total+=metric(execution.origins[permutation[i-1]],execution.origins[permutation[i]]);
        return total;
    };
    result.baseline=result.distance=cost(result.permutation);
    const auto appendBaseline=[&](int p){if(p>=0 && (result.baselineRoute.empty() || result.baselineRoute.back()!=p)) result.baselineRoute.push_back(p);};
    appendBaseline(requestedStart);
    for(int p:farmCache[size ? execution.origins[0]:-1]) appendBaseline(p);
    for(int p:execution.origins) appendBaseline(p);
    // Keep the closing edge of EVERY triangle fixed, including null cycles.
    // This preserves which largest field is formed on each side of a link.
    std::vector<std::set<int>> dependency(size);
    std::map<Edge,int> index;for(int i=0;i<size;++i) index[execution.order[i]]=i;
    for(const auto& t:geometry.triangles(geometry.graph)) {
        std::vector<int> steps;
        for(auto edge:{edgeKey(t[0],t[1]),edgeKey(t[1],t[2]),edgeKey(t[0],t[2])}) if(index.count(edge)) steps.push_back(index[edge]);
        if(steps.size()>1) {const int last=*std::max_element(steps.begin(),steps.end());for(int other:steps) if(other!=last) dependency[last].insert(other);}
    }
    // A long outgoing link must precede any field that covers its origin.
    std::vector<bool> longLink(size,false);for(int i=0;i<size;++i) longLink[i]=geometry.distanceMeters(execution.order[i])>=2000;
    for(int field=0;field<size;++field) for(const auto& t:execution.made[field]) for(int link=0;link<field;++link)
        if(longLink[link] && geometry.inside(t,execution.origins[link])) dependency[field].insert(link);
    std::vector<std::vector<int>> children(size);std::vector<int> initial(size,0);
    for(int i=0;i<size;++i) {initial[i]=static_cast<int>(dependency[i].size());for(int parent:dependency[i]) children[parent].push_back(i);}
    const int trials=size<=200 ? 24:8;
    std::vector<int> origins=execution.origins;std::sort(origins.begin(),origins.end());origins.erase(std::unique(origins.begin(),origins.end()),origins.end());
    std::vector<int> seedRank(n,n);int nextRank=0;
    for(const auto& value:seed) {const int id=value.asInt();if(id<0 || id>=n) throw std::runtime_error("Route seed Portal ID is out of range.");seedRank[id]=nextRank++;}
    for(int trial=0;trial<trials;++trial) {
        auto indegree=initial;std::vector<bool> used(size,false);std::vector<int> order;
        int current=requestedStart;
        if(current<0 && !origins.empty()) current=origins[(trial/3)%origins.size()];
        for(int step=0;step<size;++step) {
            int chosen=-1;double score=1e100;
            for(int i=0;i<size;++i) if(!used[i] && !indegree[i]) {
                const int origin=execution.origins[i];
                double value=metric(current,origin);
                if(trial%3==1) value*=1+0.15*(edgeHash(execution.order[i],trial)%11)/10.;
                if(trial%3==2) value+=0.03*metric(origin,execution.order[i].first==origin ? execution.order[i].second:execution.order[i].first);
                if(trial==trials-1 && !seed.empty()) value=seedRank[origin]+1e-4*value;
                if(value<score-1e-12 || (std::abs(value-score)<1e-12 && i<chosen)) {score=value;chosen=i;}
            }
            if(chosen<0) throw std::runtime_error("Execution dependency cycle.");
            used[chosen]=true;order.push_back(chosen);current=execution.origins[chosen];for(int child:children[chosen]) --indegree[child];
        }
        ++result.candidates;const double distance=cost(order);
        if(distance<result.distance-1e-9) {result.distance=distance;result.permutation=order;}
    }
    result.farms=farmCache[size ? execution.origins[result.permutation.front()]:-1];
    Fan reordered=execution;
    for(int i=0;i<size;++i) {const int old=result.permutation[i];reordered.order[i]=execution.order[old];reordered.origins[i]=execution.origins[old];reordered.made[i]=execution.made[old];}
    execution=reordered;return result;
}

Input documentInput(const Json::Value& document) {
    Input input;input.maxfield=document["inputFormat"].asString()=="maxfield";
    input.anchorGuid=document["sourcePlan"]["anchorRef"].asString();
    input.sourcePlan=document["sourcePlan"];
    const auto& portals=document["portals"];
    if(!portals.isArray() || portals.empty() || portals.size()>1000) throw std::runtime_error("Expected 1-1000 normalized Portals.");
    input.portals.resize(portals.size());std::set<int> ids;
    for(const auto& p:portals) {
        const int id=p["id"].asInt();if(id<0 || id>=static_cast<int>(portals.size()) || !ids.insert(id).second) throw std::runtime_error("Invalid normalized Portal ID.");
        Json::Value v;v["guid"]=p["ref"];v["label"]=p["name"];v["latlng"]=p["latlng"];
        auto portal=readPortal(v);portal.inputId=id;portal.realGuid=p["guid"].isString();portal.keys=p["keys"].asInt();portal.keysProvided=p["keysProvided"].asBool();portal.sbul=p["sbul"].asBool();input.portals[id]=portal;
    }
    for(const auto& e:document["existingLinks"]) input.existingLinks.push_back({e["fromId"].asInt(),e["toId"].asInt()});
    return input;
}
double numericCoordinate(const Json::Value& value) {
    if(value.isNumeric()) return value.asDouble();
    if(value.isString()) {std::istringstream stream(value.asString());double result;if(stream>>result) {stream>>std::ws;if(stream.eof() && std::isfinite(result)) return result;}}
    throw std::runtime_error("Invalid DrawTools coordinate.");
}
std::vector<Edge> drawingEdges(const Input& input,const Json::Value& drawings) {
    std::set<Edge> edges;
    const auto endpoint=[&](const Json::Value& point) {
        const double lat=numericCoordinate(point["lat"]),lng=numericCoordinate(point["lng"]);
        int result=-1;double closest=1e100;
        for(const auto& p:input.portals) {
            const double gap=std::abs(p.lat-lat)+std::abs(std::remainder(p.lng-lng,360.));
            if(gap<1.1e-6 && gap<closest) {closest=gap;result=p.inputId;}
        }
        if(result<0) throw std::runtime_error("A layout endpoint does not match any input Portal.");
        return result;
    };
    for(const auto& item:drawings) {
        if(item["type"].asString()!="polyline" && item["type"].asString()!="polygon") continue;
        const auto& points=item["latLngs"];
        for(Json::ArrayIndex i=1;i<points.size();++i) {const int a=endpoint(points[i-1]),b=endpoint(points[i]);if(a==b) throw std::runtime_error("Collapsed layout link.");edges.insert(edgeKey(a,b));}
        if(item["type"].asString()=="polygon" && points.size()>2) {const int a=endpoint(points[0]),b=endpoint(points[points.size()-1]);if(a!=b) edges.insert(edgeKey(a,b));}
    }
    for(auto e:input.existingLinks) edges.insert(edgeKey(e.first,e.second));
    return {edges.begin(),edges.end()};
}
#endif
