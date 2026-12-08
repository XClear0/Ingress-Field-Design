// Included by fan-choose.cpp after its input/Portal types, inside its private
// namespace. No independent parser, export format, or planning implementation.
#ifndef FANFIELD_AP_H
#define FANFIELD_AP_H

using Edge = std::pair<int, int>;
using Triangle = std::array<int, 3>;
Edge edgeKey(int a, int b) { return {std::min(a, b), std::max(a, b)}; }
const int linkAP = 313, fieldAP = 1250;
const double geometryEpsilon = 1e-12;

struct Ray { Portal portal; double bearing, distance; };
struct Fan {
    Portal anchor;
    std::vector<Ray> rays;
    std::vector<Edge> order;
    std::vector<int> origins;
    std::vector<Triangle> initialFields;
    std::vector<std::vector<Triangle>> made;
    double span = 0;
    int edgeUpper = 0, fieldUpper = 0, forcedFieldLoss = 0, candidates = 0;
    long long ap = -1, upperAP = 0;
    bool optimal = false;
};
struct Point { double x, y; };
struct Graph {
    int n;
    std::vector<unsigned char> matrix;
    std::vector<std::vector<int>> neighbors;
    explicit Graph(int size) : n(size), matrix(size * size, 0), neighbors(size) {}
    bool has(int a, int b) const { return matrix[a * n + b] != 0; }
    void add(int a, int b) {
        if (has(a, b)) return;
        matrix[a * n + b] = matrix[b * n + a] = 1;
        neighbors[a].push_back(b); neighbors[b].push_back(a);
    }
    void remove(int a, int b) { matrix[a * n + b] = matrix[b * n + a] = 0; }
    template<class Action> void common(int a, int b, Action action) const {
        const auto& list = neighbors[neighbors[a].size() < neighbors[b].size() ? a : b];
        for (int c : list) if (has(a, c) && has(b, c)) action(c);
    }
};
struct StarGeometry {
    const Input& input;
    int n, anchor, boundaryCount = 0, edgeUpper = 0, fieldUpper = 0;
    std::vector<Point> points;
    std::vector<Ray> rays;
    std::vector<int> rank;
    std::vector<bool> boundary;
    std::vector<unsigned char> visible;
    std::vector<Edge> options, hullEdges;
    double span = 0;

    double turn(int a, int b, int c) const {
        return (points[b].x - points[a].x) * (points[c].y - points[a].y) -
               (points[b].y - points[a].y) * (points[c].x - points[a].x);
    }
    double distanceSquared(Edge edge) const {
        const double x = points[edge.first].x - points[edge.second].x, y = points[edge.first].y - points[edge.second].y;
        return x * x + y * y;
    }
    double distanceMeters(Edge edge) const {
        const Vector& a = input.portals[edge.first].position;
        const Vector& b = input.portals[edge.second].position;
        return earthRadiusKm * 1000 * std::atan2(length(cross(a, b)), dot(a, b));
    }
    bool inside(const Triangle& triangle, int point) const {
        const double a = turn(triangle[0], triangle[1], point), b = turn(triangle[1], triangle[2], point), c = turn(triangle[2], triangle[0], point);
        return (a > geometryEpsilon && b > geometryEpsilon && c > geometryEpsilon) ||
               (a < -geometryEpsilon && b < -geometryEpsilon && c < -geometryEpsilon);
    }
    bool crosses(Edge a, Edge b) const {
        if (a.first == b.first || a.first == b.second || a.second == b.first || a.second == b.second) return false;
        const double c = turn(a.first, a.second, b.first), d = turn(a.first, a.second, b.second);
        const double e = turn(b.first, b.second, a.first), f = turn(b.first, b.second, a.second);
        return ((c > geometryEpsilon && d < -geometryEpsilon) || (d > geometryEpsilon && c < -geometryEpsilon)) &&
               ((e > geometryEpsilon && f < -geometryEpsilon) || (f > geometryEpsilon && e < -geometryEpsilon));
    }
    bool spoke(Edge edge) const { return edge.first == anchor || edge.second == anchor; }
    bool required(Edge edge) const { return spoke(edge); }
    std::vector<Triangle> triangles(const Graph& graph) const {
        std::vector<Triangle> result;
        for (int a = 0; a < n; ++a) for (int b : graph.neighbors[a]) if (b > a && graph.has(a, b)) {
            graph.common(a, b, [&](int c) {
                if (c > b && std::abs(turn(a, b, c)) > geometryEpsilon) result.push_back({{a, b, c}});
            });
        }
        return result;
    }
    explicit StarGeometry(const Input& data) : input(data), n(static_cast<int>(data.portals.size())), anchor(-1), points(n), rank(n, -1), boundary(n, false), visible(n * n, 0) {
        if (n < 2) throw std::runtime_error("At least two distinct Portals are required.");
        for (const auto& portal : input.portals) if (portal.guid == input.anchorGuid) anchor = portal.inputId;
        if (anchor < 0) throw std::runtime_error("Anchor not found.");
        const Portal& origin = input.portals[anchor];
        const double latitude = origin.lat * pi / 180, longitude = origin.lng * pi / 180;
        const Vector east = {-std::sin(longitude), std::cos(longitude), 0};
        const Vector north = {-std::sin(latitude) * std::cos(longitude), -std::sin(latitude) * std::sin(longitude), std::cos(latitude)};
        double scale = 0;
        for (const auto& portal : input.portals) {
            if (portal.inputId == anchor) continue;
            const double cosine = dot(origin.position, portal.position);
            const double distance = std::atan2(length(cross(origin.position, portal.position)), cosine);
            if (distance <= epsilon) throw std::runtime_error("All-Portal constraint: Portal ID " + std::to_string(portal.inputId) + " coincides with the anchor; cannot silently exclude it.");
            if (cosine <= epsilon) throw std::runtime_error("Portal must be less than 90 degrees from anchor: " + std::to_string(portal.inputId));
            points[portal.inputId] = {dot(portal.position, east) / cosine, dot(portal.position, north) / cosine};
            scale = std::max(scale, std::hypot(points[portal.inputId].x, points[portal.inputId].y));
            double bearing = std::atan2(points[portal.inputId].x, points[portal.inputId].y);
            if (bearing < 0) bearing += 2 * pi;
            rays.push_back({portal, bearing, distance});
            visible[anchor * n + portal.inputId] = visible[portal.inputId * n + anchor] = 1;
        }
        for (auto& point : points) { point.x /= scale; point.y /= scale; }
        std::sort(rays.begin(), rays.end(), [](const Ray& a, const Ray& b) { return a.bearing != b.bearing ? a.bearing < b.bearing : a.portal.inputId < b.portal.inputId; });
        double largest = -1;
        for (std::size_t i = 0; i < rays.size(); ++i) {
            const std::size_t next = (i + 1) % rays.size();
            const double gap = rays[next].bearing - rays[i].bearing + (next ? 0 : 2 * pi);
            if (rays.size() > 1 && gap <= epsilon) throw std::runtime_error("All-Portal constraint: Portal IDs " + std::to_string(rays[i].portal.inputId) + " and " + std::to_string(rays[next].portal.inputId) + " share an anchor ray; mandatory links overlap. Correct the coordinates or candidate set.");
            largest = std::max(largest, gap);
        }
        span = 2 * pi - largest;
        for (std::size_t i = 0; i < rays.size(); ++i) rank[rays[i].portal.inputId] = static_cast<int>(i);
        // Radial visibility: directions from a fixed endpoint all lie in one
        // open half-plane. A chord is visible exactly when it advances the
        // angular horizon beyond every intermediate spoke endpoint. O(n^2).
        for (int i = 0; i < static_cast<int>(rays.size()); ++i) {
            const int a = rays[i].portal.inputId;
            int horizon = -1;
            for (int step = 1; step < static_cast<int>(rays.size()); ++step) {
                const int j = (i + step) % static_cast<int>(rays.size()), b = rays[j].portal.inputId;
                const double gap = rays[j].bearing - rays[i].bearing + (j <= i ? 2 * pi : 0);
                if (gap >= pi - epsilon) break;
                if (horizon < 0 || turn(a, b, horizon) < -geometryEpsilon) {
                    visible[a * n + b] = visible[b * n + a] = 1;
                    options.push_back(edgeKey(a, b));
                    horizon = b;
                }
            }
        }
        std::sort(options.begin(), options.end()); options.erase(std::unique(options.begin(), options.end()), options.end());
        std::vector<int> sorted(n); std::iota(sorted.begin(), sorted.end(), 0);
        std::sort(sorted.begin(), sorted.end(), [&](int a, int b) { return points[a].x != points[b].x ? points[a].x < points[b].x : points[a].y < points[b].y; });
        std::vector<int> hull;
        for (int a : sorted) { while (hull.size() >= 2 && turn(hull[hull.size() - 2], hull.back(), a) <= geometryEpsilon) hull.pop_back(); hull.push_back(a); }
        const std::size_t lower = hull.size();
        for (int i = n - 2; i >= 0; --i) { const int a = sorted[i]; while (hull.size() > lower && turn(hull[hull.size() - 2], hull.back(), a) <= geometryEpsilon) hull.pop_back(); hull.push_back(a); }
        hull.pop_back();
        if (hull.size() < 3) { edgeUpper = n - 1; fieldUpper = 0; boundaryCount = n; std::fill(boundary.begin(), boundary.end(), true); }
        else {
            for (std::size_t i = 0; i < hull.size(); ++i) {
                const int a = hull[i], b = hull[(i + 1) % hull.size()];
                // Include collinear boundary vertices in Euler's edge bound.
                std::vector<int> side;
                for (int p = 0; p < n; ++p) if (std::abs(turn(a, b, p)) <= geometryEpsilon &&
                    (points[p].x - points[a].x) * (points[p].x - points[b].x) + (points[p].y - points[a].y) * (points[p].y - points[b].y) <= geometryEpsilon) { boundary[p] = true; side.push_back(p); }
                std::sort(side.begin(), side.end(), [&](int p, int q) { return distanceSquared(edgeKey(a, p)) < distanceSquared(edgeKey(a, q)); });
                for (std::size_t j = 1; j < side.size(); ++j) hullEdges.push_back(edgeKey(side[j - 1], side[j]));
            }
            boundaryCount = static_cast<int>(std::count(boundary.begin(), boundary.end(), true));
            edgeUpper = 3 * n - boundaryCount - 3;
            // With a universal anchor, any triangle not incident to it is
            // an empty face, except possibly the unique triangular hull.
            fieldUpper = boundary[anchor] ? 3 * n - 2 - 2 * boundaryCount : 3 * n - 3 - 2 * boundaryCount + (boundaryCount == 3 ? 1 : 0);
        }
        std::vector<int> outgoing(n, 0);
        for (std::size_t i = 0; i < input.existingLinks.size(); ++i) {
            const auto link = input.existingLinks[i];
            if (!visible[link.first * n + link.second]) throw std::runtime_error("EXISTING_LINK " + std::to_string(link.first) + " -> " + std::to_string(link.second) + " crosses a mandatory anchor link or passes through a Portal.");
            for (std::size_t j = 0; j < i; ++j) if (crosses(link, input.existingLinks[j])) throw std::runtime_error("Existing links cross each other.");
            if (++outgoing[link.first] > (input.portals[link.first].sbul ? 24 : 8)) throw std::runtime_error("Existing outgoing link capacity exceeded at Portal ID " + std::to_string(link.first));
        }
    }
};

struct Flow {
    struct Arc { int to, reverse, capacity; };
    std::vector<std::vector<Arc>> edges;
    std::vector<int> level, cursor;
    explicit Flow(int n) : edges(n), level(n), cursor(n) {}
    int add(int a, int b, int capacity) {
        const int index = static_cast<int>(edges[a].size());
        edges[a].push_back({b, static_cast<int>(edges[b].size()), capacity});
        edges[b].push_back({a, index, 0}); return index;
    }
    int send(int a, int target, int amount) {
        if (a == target) return amount;
        for (int& i = cursor[a]; i < static_cast<int>(edges[a].size()); ++i) {
            Arc& edge = edges[a][i];
            if (!edge.capacity || level[edge.to] != level[a] + 1) continue;
            const int sent = send(edge.to, target, std::min(amount, edge.capacity));
            if (sent) { edge.capacity -= sent; edges[edge.to][edge.reverse].capacity += sent; return sent; }
        }
        return 0;
    }
    int run(int source, int target) {
        int total = 0;
        while (true) {
            std::fill(level.begin(), level.end(), -1); level[source] = 0;
            std::queue<int> queue; queue.push(source);
            while (!queue.empty()) { const int a = queue.front(); queue.pop(); for (const auto& edge : edges[a]) if (edge.capacity && level[edge.to] < 0) { level[edge.to] = level[a] + 1; queue.push(edge.to); } }
            if (level[target] < 0) return total;
            std::fill(cursor.begin(), cursor.end(), 0);
            while (int amount = send(source, target, 1000000)) total += amount;
        }
    }
};

std::uint32_t edgeHash(Edge edge, int seed) {
    std::uint32_t value = static_cast<std::uint32_t>(edge.first + 1) * 2654435761u ^ static_cast<std::uint32_t>(edge.second + 1) * 2246822519u ^ static_cast<std::uint32_t>(seed + 1) * 3266489917u;
    value ^= value >> 16; value *= 2246822519u; value ^= value >> 13; return value;
}
std::vector<Edge> topology(const StarGeometry& geometry, int mode) {
    std::set<Edge> set;
    for (const auto& ray : geometry.rays) set.insert(edgeKey(geometry.anchor, ray.portal.inputId));
    for (auto edge : geometry.input.existingLinks) set.insert(edgeKey(edge.first, edge.second));
    std::vector<Edge> candidates = geometry.options;
    const std::set<Edge> hull(geometry.hullEdges.begin(), geometry.hullEdges.end());
    std::sort(candidates.begin(), candidates.end(), [&](Edge a, Edge b) {
        if (hull.count(a) != hull.count(b)) return hull.count(a) > hull.count(b);
        if (mode == 0) { const double da = geometry.distanceSquared(a), db = geometry.distanceSquared(b); return da != db ? da < db : a < b; }
        if (mode == 1) { const double da = std::abs(geometry.turn(geometry.anchor, a.first, a.second)), db = std::abs(geometry.turn(geometry.anchor, b.first, b.second)); return da != db ? da > db : a < b; }
        const auto ha = edgeHash(a, mode), hb = edgeHash(b, mode); return ha != hb ? ha < hb : a < b;
    });
    std::vector<Edge> outer;
    for (auto edge : set) if (!geometry.spoke(edge)) outer.push_back(edge);
    for (auto edge : candidates) {
        if (set.size() >= static_cast<std::size_t>(geometry.edgeUpper)) break;
        if (set.count(edge)) continue;
        bool blocked = false;
        for (auto other : outer) if (geometry.crosses(edge, other)) { blocked = true; break; }
        if (!blocked) { set.insert(edge); outer.push_back(edge); }
    }
    return std::vector<Edge>(set.begin(), set.end());
}

template<class Geometry>
std::vector<Edge> executionOrder(const Geometry& geometry, const std::vector<Edge>& finalEdges, int mode) {
    std::set<Edge> retained;
    for (auto edge : geometry.input.existingLinks) retained.insert(edgeKey(edge.first, edge.second));
    std::vector<Edge> remaining;
    for (auto edge : finalEdges) if (!retained.count(edge)) remaining.push_back(edge);
    if (mode >= 8) {
        std::sort(remaining.begin(), remaining.end(), [&](Edge a, Edge b) {
            if (geometry.spoke(a) != geometry.spoke(b)) return geometry.spoke(a) > geometry.spoke(b);
            const double aa = geometry.spoke(a) ? geometry.distanceSquared(a) : std::abs(geometry.turn(geometry.anchor, a.first, a.second));
            const double ab = geometry.spoke(b) ? geometry.distanceSquared(b) : std::abs(geometry.turn(geometry.anchor, b.first, b.second));
            return aa != ab ? (mode == 8 ? aa < ab : aa > ab) : a < b;
        });
        return remaining;
    }
    Graph graph(geometry.n); for (auto edge : finalEdges) graph.add(edge.first, edge.second);
    std::vector<Edge> reverse;
    while (!remaining.empty()) {
        std::size_t best = 0;
        std::tuple<int, int, int, std::uint32_t> bestScore;
        for (std::size_t i = 0; i < remaining.size(); ++i) {
            const Edge edge = remaining[i];
            int positive = 0, negative = 0;
            graph.common(edge.first, edge.second, [&](int third) { const double side = geometry.turn(edge.first, edge.second, third); if (side > geometryEpsilon) ++positive; if (side < -geometryEpsilon) ++negative; });
            const int loss = std::max(0, positive - 1) + std::max(0, negative - 1);
            const int hull = static_cast<int>(geometry.boundary[edge.first]) + static_cast<int>(geometry.boundary[edge.second]);
            const int spokePreference = mode % 3 == 1 ? -static_cast<int>(geometry.spoke(edge)) : mode % 3 == 2 ? static_cast<int>(geometry.spoke(edge)) : 0;
            const auto score = std::make_tuple(loss, -hull, spokePreference, edgeHash(edge, mode));
            if (!i || score < bestScore) { bestScore = score; best = i; }
        }
        const Edge edge = remaining[best]; reverse.push_back(edge); graph.remove(edge.first, edge.second);
        remaining[best] = remaining.back(); remaining.pop_back();
    }
    std::reverse(reverse.begin(), reverse.end()); return reverse;
}

template<class Geometry>
bool replay(const Geometry& geometry, const std::vector<Edge>& order, Fan& result, const std::vector<int>* fixedOrigins = nullptr) {
    Graph built(geometry.n);
    std::vector<int> remainingCapacity(geometry.n);
    for (int p = 0; p < geometry.n; ++p) remainingCapacity[p] = geometry.input.portals[p].sbul ? 24 : 8;
    for (auto edge : geometry.input.existingLinks) { built.add(edge.first, edge.second); --remainingCapacity[edge.first]; }
    const auto initial = geometry.triangles(built);
    std::vector<bool> covered(geometry.n, false);
    const auto cover = [&](const Triangle& field) { for (int p = 0; p < geometry.n; ++p) if (!covered[p] && geometry.inside(field, p)) covered[p] = true; };
    for (const auto& field : initial) cover(field);
    std::vector<std::vector<Triangle>> made;
    std::vector<Edge> executed;
    std::vector<int> allowed;
    int fieldCount = 0;
    for (auto edge : order) {
        const double distance = geometry.distanceMeters(edge);
        const int mask = ((!covered[edge.first] || distance < 2000) ? 1 : 0) | ((!covered[edge.second] || distance < 2000) ? 2 : 0);
        // Optional links with both endpoints under fields and >=2000m can
        // never be executed at this point. Keep the feasible remainder;
        // mandatory spokes must still be present in every returned plan.
        if (!mask) { if (geometry.required(edge)) return false; else continue; }
        executed.push_back(edge);
        allowed.push_back(mask);
        int left = -1, right = -1;
        double leftArea = -1, rightArea = -1;
        built.common(edge.first, edge.second, [&](int third) {
            const double area = geometry.turn(edge.first, edge.second, third);
            if (area > geometryEpsilon && area > leftArea) { left = third; leftArea = area; }
            if (area < -geometryEpsilon && -area > rightArea) { right = third; rightArea = -area; }
        });
        std::vector<Triangle> fields;
        for (int third : {left, right}) if (third >= 0) { Triangle field = {{edge.first, edge.second, third}}; std::sort(field.begin(), field.end()); fields.push_back(field); cover(field); }
        fieldCount += static_cast<int>(fields.size()); made.push_back(fields);
        built.add(edge.first, edge.second);
    }
    const int count = static_cast<int>(executed.size()), portalStart = count + 1, target = portalStart + geometry.n;
    if(fixedOrigins && fixedOrigins->size()!=executed.size()) return false;
    Flow flow(target + 1);
    std::vector<std::vector<std::pair<int, int>>> choices(count);
    for (int i = 0; i < count; ++i) {
        flow.add(0, i + 1, 1);
        const Edge edge = executed[i];
        int first = edge.first, second = edge.second;
        if (first == geometry.anchor || (second != geometry.anchor && geometry.rank[first] < geometry.rank[second])) std::swap(first, second);
        for (int origin : {first, second}) if ((!fixedOrigins || (*fixedOrigins)[i]==origin) && (allowed[i] & (origin == edge.first ? 1 : 2))) choices[i].push_back({origin, flow.add(i + 1, portalStart + origin, 1)});
    }
    for (int p = 0; p < geometry.n; ++p) flow.add(portalStart + p, target, remainingCapacity[p]);
    if (flow.run(0, target) != count) return false;
    std::vector<int> origins(count, -1);
    for (int i = 0; i < count; ++i) for (const auto& choice : choices[i]) if (!flow.edges[i + 1][choice.second].capacity) origins[i] = choice.first;
    const long long ap = static_cast<long long>(count) * linkAP + static_cast<long long>(fieldCount) * fieldAP;
    if (ap <= result.ap) return true;
    result.order = executed; result.origins = origins; result.initialFields = initial; result.made = made; result.ap = ap;
    return true;
}

Fan solve(const Input& input) {
    const StarGeometry geometry(input);
    Fan best;
    best.anchor = input.portals[geometry.anchor]; best.rays = geometry.rays; best.span = geometry.span;
    best.edgeUpper = geometry.edgeUpper; best.fieldUpper = geometry.fieldUpper;
    Graph retained(geometry.n); for (auto edge : input.existingLinks) retained.add(edge.first, edge.second);
    const int existingFields = static_cast<int>(geometry.triangles(retained).size());
    // Triangles with two retained sides can only close on their missing
    // mandatory spoke. At most one on each side will become a field; the
    // other cycles are unavoidable null fields in every feasible plan.
    for (const auto& ray : geometry.rays) if (!retained.has(geometry.anchor, ray.portal.inputId)) {
        int positive = 0, negative = 0;
        retained.common(geometry.anchor, ray.portal.inputId, [&](int third) {
            const double side = geometry.turn(geometry.anchor, ray.portal.inputId, third);
            if (side > geometryEpsilon) ++positive;
            if (side < -geometryEpsilon) ++negative;
        });
        best.forcedFieldLoss += std::max(0, positive - 1) + std::max(0, negative - 1);
    }
    best.upperAP = (static_cast<long long>(geometry.edgeUpper) - static_cast<long long>(input.existingLinks.size())) * linkAP + static_cast<long long>(std::max(0, geometry.fieldUpper - existingFields - best.forcedFieldLoss)) * fieldAP;
    const int topologyCount = geometry.n <= 40 ? 12 : geometry.n <= 200 ? 4 : 2;
    const int orderCount = geometry.n <= 200 ? 10 : 4;
    for (int variant = 0; variant < topologyCount; ++variant) {
        const auto edges = topology(geometry, variant);
        for (int trial = 0; trial < orderCount; ++trial) {
            ++best.candidates;
            replay(geometry, executionOrder(geometry, edges, trial), best);
            if (best.ap == best.upperAP) { best.optimal = true; return best; }
        }
    }
    // Preserve a feasible all-spokes baseline if dense optional edges cannot
    // be legally scheduled with the retained fields and capacity constraints.
    std::set<Edge> baseline;
    for (const auto& ray : best.rays) baseline.insert(edgeKey(geometry.anchor, ray.portal.inputId));
    for (auto edge : input.existingLinks) baseline.insert(edgeKey(edge.first, edge.second));
    const std::vector<Edge> edges(baseline.begin(), baseline.end());
    for (int trial = 0; trial < 10; ++trial) { ++best.candidates; replay(geometry, executionOrder(geometry, edges, trial), best); }
    if (best.ap < 0) throw std::runtime_error("No executable all-Portal anchor plan found under the retained-field, 2000m under-field and outgoing-capacity constraints.");
    if (best.ap > best.upperAP) throw std::runtime_error("Geometry is too close to degenerate for a reliable AP bound; check the Portal coordinates.");
    best.optimal = best.ap == best.upperAP;
    return best;
}
#endif
