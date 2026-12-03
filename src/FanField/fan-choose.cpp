#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <json/json.h>
#include "fan-api.h"
#include "fan-files.h"

namespace {
const double pi = std::acos(-1.0);
const double epsilon = 1e-10;
const double earthRadiusKm = 6371.0088;
const std::size_t maxPortals = 1000;

struct Vector {
    double x, y, z;
};

double dot(const Vector& a, const Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vector cross(const Vector& a, const Vector& b) {
    return {a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x};
}

double length(const Vector& a) { return std::sqrt(dot(a, a)); }

struct Portal {
    std::string guid, label, latlng;
    double lat, lng;
    Vector position;
    int inputId = -1, keys = 0;
    bool realGuid = true, keysProvided = false, sbul = false;
};

Portal readPortal(const Json::Value& value) {
    if (!value.isObject() || !value["guid"].isString() ||
        value["guid"].asString().empty() || !value["latlng"].isString()) {
        throw std::runtime_error("Each portal needs a nonempty guid and a latlng string.");
    }
    Portal portal;
    portal.guid = value["guid"].asString();
    portal.label = value["label"].isString() ? value["label"].asString() : portal.guid;
    portal.latlng = value["latlng"].asString();
    std::istringstream coordinates(portal.latlng);
    char comma;
    if (!(coordinates >> portal.lat >> comma >> portal.lng) || comma != ',' ||
        !std::isfinite(portal.lat) || !std::isfinite(portal.lng) ||
        std::abs(portal.lat) > 90 || std::abs(portal.lng) > 180) {
        throw std::runtime_error("Invalid latlng for portal " + portal.guid);
    }
    coordinates >> std::ws;
    if (!coordinates.eof()) throw std::runtime_error("Invalid latlng for portal " + portal.guid);
    const double lat = portal.lat * pi / 180;
    const double lng = portal.lng * pi / 180;
    portal.position = {std::cos(lat) * std::cos(lng),
                       std::cos(lat) * std::sin(lng), std::sin(lat)};
    return portal;
}

struct Input {
    std::vector<Portal> portals;
    std::string anchorGuid;
    std::vector<std::pair<int, int>> existingLinks;
    bool maxfield = false;
};

std::string trim(const std::string& value) {
    const std::size_t first = value.find_first_not_of(" \t\r\n\v\f");
    if (first == std::string::npos) return "";
    return value.substr(first, value.find_last_not_of(" \t\r\n\v\f") - first + 1);
}

int nonNegativeInteger(const std::string& value, const std::string& field) {
    if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos) {
        throw std::runtime_error(field + " must be a non-negative integer.");
    }
    try {
        return std::stoi(value);
    } catch (const std::exception&) {
        throw std::runtime_error(field + " is too large.");
    }
}

std::string urlDecode(const std::string& value) {
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%') {
            if (i + 2 >= value.size() ||
                !std::isxdigit(static_cast<unsigned char>(value[i + 1])) ||
                !std::isxdigit(static_cast<unsigned char>(value[i + 2]))) {
                throw std::runtime_error("Invalid URL escape.");
            }
            result += static_cast<char>(std::stoi(value.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else result += value[i] == '+' ? ' ' : value[i];
    }
    return result;
}

std::string coordinatesFromUrl(const std::string& url) {
    if (url.compare(0, 26, "https://intel.ingress.com/") != 0 &&
        url.compare(0, 25, "http://intel.ingress.com/") != 0) {
        throw std::runtime_error("Expected an Intel URL from intel.ingress.com.");
    }
    const std::size_t query = url.find('?');
    if (query == std::string::npos) throw std::runtime_error("Intel URL is missing pll=lat,lng.");
    std::istringstream parameters(url.substr(query + 1));
    std::string parameter, coordinates;
    bool found = false;
    while (std::getline(parameters, parameter, '&')) {
        if (parameter.compare(0, 4, "pll=") != 0) continue;
        if (found) throw std::runtime_error("Intel URL has multiple pll parameters.");
        found = true;
        coordinates = trim(urlDecode(parameter.substr(4)));
    }
    if (!found || coordinates.empty()) throw std::runtime_error("Intel URL is missing pll=lat,lng.");
    return coordinates;
}

Input readMaxfield(const std::string& content) {
    Input input;
    input.maxfield = true;
    struct Directive { int from, to, line; };
    std::vector<Directive> directives;
    std::set<std::pair<double, double>> coordinates;
    std::istringstream stream(content);
    std::string line;
    int lineNumber = 0;
    while (std::getline(stream, line)) {
        ++lineNumber;
        line = trim(line.substr(0, line.find('#')));
        if (line.empty()) continue;
        try {
            std::vector<std::string> fields;
            std::size_t start = 0, separator;
            do {
                separator = line.find(';', start);
                fields.push_back(trim(line.substr(start, separator == std::string::npos ? separator : separator - start)));
                start = separator == std::string::npos ? line.size() : separator + 1;
            } while (separator != std::string::npos);
            if (fields.size() < 2 || fields[0].empty()) {
                throw std::runtime_error("Expected Portal name; Intel URL; optional keys; optional SBUL.");
            }
            std::string kind = fields[0];
            std::transform(kind.begin(), kind.end(), kind.begin(), [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
            if (kind == "EXISTING_LINK") {
                if (fields.size() != 3) throw std::runtime_error("EXISTING_LINK needs exactly two Portal IDs.");
                directives.push_back({nonNegativeInteger(fields[1], "Origin ID"), nonNegativeInteger(fields[2], "Destination ID"), lineNumber});
                continue;
            }
            Json::Value value(Json::objectValue);
            value["guid"] = "maxfield-portal-" + std::to_string(input.portals.size());
            value["label"] = fields[0];
            bool haveUrl = false, haveKeys = false, haveSbul = false;
            int keys = 0;
            for (std::size_t i = 1; i < fields.size(); ++i) {
                if (fields[i].empty() || fields[i] == "undefined") continue;
                std::string lower = fields[i];
                std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                if (lower == "sbul") {
                    if (haveSbul) throw std::runtime_error("Multiple SBUL entries.");
                    haveSbul = true;
                } else if (fields[i].compare(0, 7, "http://") == 0 || fields[i].compare(0, 8, "https://") == 0) {
                    if (haveUrl) throw std::runtime_error("Multiple Intel URLs.");
                    value["latlng"] = coordinatesFromUrl(fields[i]);
                    haveUrl = true;
                } else {
                    if (haveKeys) throw std::runtime_error("Multiple key counts or unknown Portal property.");
                    keys = nonNegativeInteger(fields[i], "Key count or Portal property");
                    haveKeys = true;
                }
            }
            if (!haveUrl) throw std::runtime_error("Portal is missing an Intel URL.");
            Portal portal = readPortal(value);
            if (!coordinates.emplace(portal.lat, portal.lng).second) {
                throw std::runtime_error("Duplicate Portal coordinates; remove duplicates before assigning IDs.");
            }
            portal.inputId = static_cast<int>(input.portals.size());
            portal.realGuid = false;
            portal.keys = keys;
            portal.keysProvided = haveKeys;
            portal.sbul = haveSbul;
            input.portals.push_back(portal);
            if (input.portals.size() > maxPortals) throw std::runtime_error("At most 1000 portals are supported.");
        } catch (const std::exception& error) {
            throw std::runtime_error("Line " + std::to_string(lineNumber) + ": " + error.what());
        }
    }
    std::set<std::pair<int, int>> seen;
    for (const auto& link : directives) {
        const std::string context = "Line " + std::to_string(link.line) + ": ";
        if (link.from >= static_cast<int>(input.portals.size()) || link.to >= static_cast<int>(input.portals.size())) {
            throw std::runtime_error(context + "EXISTING_LINK Portal ID is out of range.");
        }
        if (link.from == link.to) throw std::runtime_error(context + "EXISTING_LINK cannot link a Portal to itself.");
        const auto edge = std::minmax(link.from, link.to);
        if (!seen.emplace(edge.first, edge.second).second) throw std::runtime_error(context + "Duplicate EXISTING_LINK.");
        input.existingLinks.emplace_back(link.from, link.to);
    }
    if (input.portals.empty()) throw std::runtime_error("No Portal rows found in Maxfield input.");
    return input;
}

Input readBookmarks(const std::string& content, std::vector<std::string>& defaultAnchors) {
    std::istringstream stream(content);
    Json::CharReaderBuilder reader;
    Json::CharReaderBuilder::strictMode(&reader.settings_);
    reader["allowComments"] = false;
    reader["allowTrailingCommas"] = false;
    Json::Value document;
    std::string errors;
    if (!Json::parseFromStream(reader, stream, &document, &errors)) {
        throw std::runtime_error("Invalid bookmarks JSON: " + errors);
    }
    const Json::Value& folders = document["portals"];
    if (!folders.isObject()) throw std::runtime_error("Input must contain a portals object.");
    std::map<std::string, Portal> unique;
    for (const auto& folder : folders.getMemberNames()) {
        if (!folders[folder].isObject()) throw std::runtime_error("Invalid portal folder: " + folder);
        const Json::Value& entries = folders[folder]["bkmrk"];
        if (entries.isNull()) continue;
        if (!entries.isObject()) throw std::runtime_error("Invalid bkmrk object in folder: " + folder);
        for (const auto& key : entries.getMemberNames()) {
            const Portal portal = readPortal(entries[key]);
            const auto existing = unique.find(portal.guid);
            if (existing != unique.end() &&
                (std::abs(existing->second.lat - portal.lat) > epsilon ||
                 std::abs(existing->second.lng - portal.lng) > epsilon)) {
                throw std::runtime_error("Conflicting coordinates for guid: " + portal.guid);
            }
            unique.emplace(portal.guid, portal);
            if (folder == "idA") defaultAnchors.push_back(portal.guid);
            if (unique.size() > maxPortals) throw std::runtime_error("At most 1000 unique portals are supported.");
        }
    }
    Input input;
    for (const auto& entry : unique) {
        Portal portal = entry.second;
        portal.inputId = static_cast<int>(input.portals.size());
        input.portals.push_back(portal);
    }
    return input;
}

Input readInput(const std::string& path, const std::string& requestedAnchor, int anchorId, bool listing) {
    std::string content = fanfield::files::read(path);
    if (content.compare(0, 3, "\xef\xbb\xbf") == 0) content.erase(0, 3);
    content = trim(content);
    std::vector<std::string> defaultAnchors;
    const std::string firstLine = content.substr(0, content.find('\n'));
    const std::size_t delimiter = firstLine.find(';');
    const std::string firstProperty = delimiter == std::string::npos ? "" : trim(firstLine.substr(delimiter + 1));
    const bool portalRow = firstProperty.compare(0, 7, "http://") == 0 || firstProperty.compare(0, 8, "https://") == 0;
    Input input = !portalRow && !content.empty() && (content[0] == '{' || content[0] == '[')
        ? readBookmarks(content, defaultAnchors) : readMaxfield(content);
    if (listing) {
        if (defaultAnchors.size() == 1) input.anchorGuid = defaultAnchors.front();
        return input;
    }
    if (anchorId >= 0) {
        if (anchorId >= static_cast<int>(input.portals.size())) throw std::runtime_error("Anchor ID is out of range.");
        input.anchorGuid = input.portals[anchorId].guid;
    } else if (input.maxfield) {
        throw std::runtime_error("Maxfield input requires --anchor-id N. Use --list-portals to see IDs.");
    } else if (!requestedAnchor.empty()) {
        input.anchorGuid = requestedAnchor;
    } else if (defaultAnchors.size() == 1) {
        input.anchorGuid = defaultAnchors.front();
    } else throw std::runtime_error("Specify --anchor GUID, --anchor-id N, or put exactly one portal in idA.");
    const auto anchor = std::find_if(input.portals.begin(), input.portals.end(), [&](const Portal& portal) {
        return portal.guid == input.anchorGuid;
    });
    if (anchor == input.portals.end()) throw std::runtime_error("Anchor GUID not found: " + input.anchorGuid);
    return input;
}

struct Ray {
    Portal portal;
    double bearing, distance;
};

struct Fan {
    Portal anchor;
    std::vector<Ray> rays;
    int skippedCoincident = 0, skippedSameBearing = 0;
    double span = 0;
};

bool closer(const Ray& a, const Ray& b) {
    return a.distance < b.distance || (a.distance == b.distance && a.portal.guid < b.portal.guid);
}

using Edge = std::pair<int, int>;
Edge edgeKey(int a, int b) { return {std::min(a, b), std::max(a, b)}; }

Fan solve(const Input& input) {
    Fan fan;
    for (const auto& portal : input.portals) if (portal.guid == input.anchorGuid) fan.anchor = portal;
    const double lat = fan.anchor.lat * pi / 180;
    const double lng = fan.anchor.lng * pi / 180;
    const Vector east = {-std::sin(lng), std::cos(lng), 0};
    const Vector north = {-std::sin(lat) * std::cos(lng),
                          -std::sin(lat) * std::sin(lng), std::cos(lat)};
    std::vector<Ray> rays;
    for (const auto& portal : input.portals) {
        if (portal.guid == input.anchorGuid) continue;
        const double cosine = dot(fan.anchor.position, portal.position);
        const double distance = std::atan2(length(cross(fan.anchor.position, portal.position)), cosine);
        if (distance <= epsilon) {
            ++fan.skippedCoincident;
            continue;
        }
        // In the anchor's open hemisphere, gnomonic projection maps minor
        // great-circle arcs to straight segments and preserves intersections.
        if (cosine <= epsilon) {
            throw std::runtime_error("Portal must be less than 90 degrees from anchor: " + portal.guid);
        }
        double bearing = std::atan2(dot(portal.position, east), dot(portal.position, north));
        if (bearing < 0) bearing += 2 * pi;
        rays.push_back({portal, bearing, distance});
    }
    const auto byBearing = [](const Ray& a, const Ray& b) {
        return a.bearing < b.bearing || (a.bearing == b.bearing && a.portal.guid < b.portal.guid);
    };
    std::sort(rays.begin(), rays.end(), byBearing);
    // A farther portal on the same ray would put a spoke through a nearer
    // portal. Keep only the nearest, with a GUID tie-break for reproducibility.
    for (const auto& ray : rays) {
        if (!fan.rays.empty() && ray.bearing - fan.rays.back().bearing <= epsilon) {
            if (closer(ray, fan.rays.back())) fan.rays.back() = ray;
            ++fan.skippedSameBearing;
        } else {
            fan.rays.push_back(ray);
        }
    }
    if (fan.rays.size() > 1 &&
        2 * pi - fan.rays.back().bearing + fan.rays.front().bearing <= epsilon) {
        if (closer(fan.rays.back(), fan.rays.front())) fan.rays.front() = fan.rays.back();
        fan.rays.pop_back();
        ++fan.skippedSameBearing;
    }
    std::sort(fan.rays.begin(), fan.rays.end(), byBearing);
    if (fan.rays.size() < 2) throw std::runtime_error("At least two distinct candidate bearings are required.");
    // Cut at the largest cyclic gap. All remaining gaps are < pi, so adjacent
    // spokes bound disjoint wedges and their rim edges cannot cross any spoke.
    // With m distinct rays, this open fan attains the maximum m-1 fan triangles.
    std::size_t start = 0;
    double largestGap = -1;
    std::set<Edge> requiredRims;
    for (const auto& link : input.existingLinks) {
        if (link.first != fan.anchor.inputId && link.second != fan.anchor.inputId) {
            requiredRims.insert(edgeKey(link.first, link.second));
        }
    }
    for (std::size_t i = 0; i < fan.rays.size(); ++i) {
        const std::size_t next = (i + 1) % fan.rays.size();
        // Retained rim edges cannot be the open fan's cut. With just two
        // rays, both cyclic gaps refer to the same (always retained) rim.
        if (fan.rays.size() > 2 && requiredRims.count(edgeKey(fan.rays[i].portal.inputId, fan.rays[next].portal.inputId))) continue;
        const double gap = fan.rays[next].bearing - fan.rays[i].bearing + (next == 0 ? 2 * pi : 0);
        if (gap > largestGap) { largestGap = gap; start = next; }
    }
    if (largestGap < 0) throw std::runtime_error("Retained rim links form a closed ring; an open fan needs a free cut.");
    std::rotate(fan.rays.begin(), fan.rays.begin() + start, fan.rays.end());
    fan.span = 2 * pi - largestGap;
    for (std::size_t i = 1; i < fan.rays.size(); ++i) {
        double gap = fan.rays[i].bearing - fan.rays[i - 1].bearing;
        if (gap < 0) gap += 2 * pi;
        if (gap <= epsilon || gap >= pi - epsilon) {
            throw std::runtime_error("Candidate bearings cannot form a nondegenerate open fan.");
        }
    }
    return fan;
}

std::set<Edge> retainedFanEdges(const Input& input, const Fan& fan) {
    std::set<Edge> edges, retained;
    for (std::size_t i = 0; i < fan.rays.size(); ++i) {
        edges.insert(edgeKey(fan.anchor.inputId, fan.rays[i].portal.inputId));
        if (i) edges.insert(edgeKey(fan.rays[i - 1].portal.inputId, fan.rays[i].portal.inputId));
    }
    for (const auto& link : input.existingLinks) {
        const Edge edge = edgeKey(link.first, link.second);
        if (!edges.count(edge)) {
            throw std::runtime_error("EXISTING_LINK " + std::to_string(link.first) + " -> " + std::to_string(link.second) +
                                     " is incompatible with this open fan (non-neighboring or excluded Portal).");
        }
        retained.insert(edge);
    }
    return retained;
}

Json::Value bookmark(const Portal& portal) {
    Json::Value value(Json::objectValue);
    value["guid"] = portal.guid;
    value["label"] = portal.label;
    value["latlng"] = portal.latlng;
    return value;
}

Json::Value point(const Portal& portal) {
    Json::Value value(Json::objectValue);
    value["lat"] = portal.lat;
    value["lng"] = portal.lng;
    return value;
}

std::string overlayName(const Portal& portal) {
    // Overlay parses one record per line (Java split("\\R")). Normalize all
    // line separators, including NEL and Unicode line/paragraph separators.
    std::string name;
    bool space = false;
    for (std::size_t i = 0; i < portal.label.size();) {
        std::size_t separator = 0;
        const unsigned char ch = static_cast<unsigned char>(portal.label[i]);
        if (ch <= 0x20 || ch == 0x7f) separator = 1;
        else if (portal.label.compare(i, 2, "\xc2\x85") == 0) separator = 2;
        else if (portal.label.compare(i, 3, "\xe2\x80\xa8") == 0 ||
                 portal.label.compare(i, 3, "\xe2\x80\xa9") == 0) separator = 3;
        if (separator) {
            space = !name.empty();
            i += separator;
        } else {
            if (space) name += ' ';
            name += portal.label[i++];
            space = false;
        }
    }
    if (!name.empty()) return name;
    if (portal.label != portal.guid) {
        Portal fallback = portal;
        fallback.label = portal.guid;
        return overlayName(fallback);
    }
    return "Unnamed Portal";
}

Json::Value makeResult(const Input& input, const Fan& fan) {
    Json::Value result(Json::objectValue);
    Json::Value& bookmarks = result["bookmarks"];
    bookmarks["maps"]["idOthers"]["label"] = "Others";
    bookmarks["maps"]["idOthers"]["state"] = 0;
    bookmarks["maps"]["idOthers"]["bkmrk"] = Json::Value(Json::objectValue);
    bookmarks["portals"]["idA"]["label"] = "Fixed anchor";
    bookmarks["portals"]["idA"]["state"] = 0;
    bookmarks["portals"]["idA"]["bkmrk"] = Json::Value(Json::objectValue);
    if (fan.anchor.realGuid) bookmarks["portals"]["idA"]["bkmrk"]["anchor"] = bookmark(fan.anchor);
    bookmarks["portals"]["idOthers"]["label"] = "Fan order";
    bookmarks["portals"]["idOthers"]["state"] = 0;
    bookmarks["portals"]["idOthers"]["bkmrk"] = Json::Value(Json::objectValue);
    Json::Value& plan = result["plan"];
    plan["inputFormat"] = input.maxfield ? "maxfield" : "bookmarks";
    plan["bookmarksAvailable"] = !input.maxfield;
    plan["anchorGuid"] = fan.anchor.realGuid ? Json::Value(fan.anchor.guid) : Json::Value();
    plan["anchorRef"] = fan.anchor.guid;
    plan["anchorInputId"] = fan.anchor.inputId;
    plan["agentNumber"] = 1;
    plan["inputPortalCount"] = static_cast<int>(input.portals.size());
    plan["selectedPortalCount"] = static_cast<int>(fan.rays.size()) + 1;
    plan["fieldCount"] = static_cast<int>(fan.rays.size()) - 1;
    plan["existingLinkCount"] = static_cast<int>(input.existingLinks.size());
    plan["spanDegrees"] = fan.span * 180 / pi;
    plan["skippedCoincident"] = fan.skippedCoincident;
    plan["skippedSameBearing"] = fan.skippedSameBearing;
    plan["totalLinkDistanceKm"] = 0.0;
    plan["keyRequirements"] = Json::Value(Json::objectValue);
    plan["steps"] = Json::Value(Json::arrayValue);
    plan["fields"] = Json::Value(Json::arrayValue);
    plan["existingLinks"] = Json::Value(Json::arrayValue);
    std::set<int> included = {fan.anchor.inputId};
    for (const auto& ray : fan.rays) included.insert(ray.portal.inputId);
    std::vector<int> numbers(input.portals.size(), -1);
    if (input.maxfield) {
        for (const auto& portal : input.portals) numbers[portal.inputId] = portal.inputId;
    } else {
        numbers[fan.anchor.inputId] = 0;
        int next = 1;
        for (const auto& ray : fan.rays) numbers[ray.portal.inputId] = next++;
        for (const auto& portal : input.portals) if (numbers[portal.inputId] < 0) numbers[portal.inputId] = next++;
    }
    const auto addPlanPortal = [&](const Portal& portal, int number) {
        Json::Value entry(Json::objectValue);
        entry["number"] = number;
        entry["inputId"] = portal.inputId;
        entry["ref"] = portal.guid;
        entry["guid"] = portal.realGuid ? Json::Value(portal.guid) : Json::Value();
        entry["name"] = overlayName(portal);
        entry["latlng"] = portal.latlng;
        entry["keysAvailable"] = portal.keys;
        entry["keysProvided"] = portal.keysProvided;
        entry["sbul"] = portal.sbul;
        entry["selected"] = included.count(portal.inputId) != 0;
        plan["portals"].append(entry);
    };
    addPlanPortal(fan.anchor, numbers[fan.anchor.inputId]);
    result["drawtools"] = Json::Value(Json::arrayValue);
    std::set<Edge> graph = retainedFanEdges(input, fan);
    std::vector<int> outgoing(input.portals.size(), 0);
    const auto drawLink = [&](const Portal& from, const Portal& to, const char* color) {
        Json::Value line(Json::objectValue);
        line["type"] = "polyline";
        line["color"] = color;
        line["latLngs"].append(point(from));
        line["latLngs"].append(point(to));
        result["drawtools"].append(line);
    };
    for (const auto& link : input.existingLinks) {
        const Portal& from = input.portals[link.first];
        const Portal& to = input.portals[link.second];
        drawLink(from, to, "#FF9900");
        ++outgoing[link.first];
        Json::Value entry(Json::objectValue);
        entry["from"] = from.guid;
        entry["to"] = to.guid;
        entry["fromNumber"] = numbers[from.inputId];
        entry["toNumber"] = numbers[to.inputId];
        plan["existingLinks"].append(entry);
    }
    std::vector<bool> completed(fan.rays.size() - 1, false);
    std::map<Edge, std::vector<std::size_t>> edgeFields;
    const auto fieldComplete = [&](std::size_t index) {
        const int a = fan.anchor.inputId, b = fan.rays[index].portal.inputId, c = fan.rays[index + 1].portal.inputId;
        return graph.count(edgeKey(a, b)) && graph.count(edgeKey(a, c)) && graph.count(edgeKey(b, c));
    };
    int initialFields = 0;
    for (std::size_t i = 0; i < completed.size(); ++i) {
        const int a = fan.anchor.inputId, b = fan.rays[i].portal.inputId, c = fan.rays[i + 1].portal.inputId;
        for (const Edge& edge : {edgeKey(a, b), edgeKey(a, c), edgeKey(b, c)}) edgeFields[edge].push_back(i);
        completed[i] = fieldComplete(i);
        if (completed[i]) ++initialFields;
        Json::Value field(Json::arrayValue);
        field.append(fan.anchor.guid);
        field.append(fan.rays[i].portal.guid);
        field.append(fan.rays[i + 1].portal.guid);
        plan["fields"].append(field);
    }
    plan["existingFieldCount"] = initialFields;
    plan["newFieldCount"] = static_cast<int>(completed.size()) - initialFields;
    const auto addLink = [&](const Portal& from, const Portal& to) {
        if (!graph.insert(edgeKey(from.inputId, to.inputId)).second) return;
        ++outgoing[from.inputId];
        drawLink(from, to, "#0099FF");
        Json::Value step(Json::objectValue);
        step["step"] = static_cast<int>(plan["steps"].size()) + 1;
        step["from"] = from.guid;
        step["to"] = to.guid;
        int closed = 0;
        for (const std::size_t i : edgeFields[edgeKey(from.inputId, to.inputId)]) if (!completed[i] && fieldComplete(i)) {
            completed[i] = true;
            ++closed;
        }
        step["closesField"] = closed > 0;
        step["fieldCount"] = closed;
        plan["steps"].append(step);
        const int keys = plan["keyRequirements"][to.guid].asInt();
        plan["keyRequirements"][to.guid] = keys + 1;
        const double distance = earthRadiusKm * std::atan2(length(cross(from.position, to.position)), dot(from.position, to.position));
        plan["totalLinkDistanceKm"] = plan["totalLinkDistanceKm"].asDouble() + distance;
    };
    for (std::size_t i = 0; i < fan.rays.size(); ++i) {
        const Portal& portal = fan.rays[i].portal;
        std::ostringstream key;
        key.width(4); key.fill('0'); key << i + 1;
        if (portal.realGuid) bookmarks["portals"]["idOthers"]["bkmrk"][key.str()] = bookmark(portal);
        addPlanPortal(portal, numbers[portal.inputId]);
        plan["portalOrder"].append(portal.guid);
        addLink(portal, fan.anchor);
        if (i != 0) {
            addLink(portal, fan.rays[i - 1].portal);
        }
    }
    for (const auto& portal : input.portals) if (!included.count(portal.inputId)) addPlanPortal(portal, numbers[portal.inputId]);
    for (const auto& portal : input.portals) {
        // Match Maxfield's convention: SBUL means deployed with two SBULs.
        const int limit = portal.sbul ? 24 : 8;
        if (outgoing[portal.inputId] > limit) throw std::runtime_error("Outgoing link capacity exceeded at Portal ID " + std::to_string(portal.inputId));
    }
    const Json::Value& requiredKeys = plan["keyRequirements"];
    for (auto& portal : plan["portals"]) {
        const int required = requiredKeys[portal["ref"].asString()].asInt();
        portal["keysRequired"] = required;
        portal["keysToFarm"] = std::max(0, required - portal["keysAvailable"].asInt());
    }
    plan["linkCount"] = static_cast<int>(plan["steps"].size());
    if (plan["steps"].empty()) throw std::runtime_error("All fan links already exist; there are no new Overlay assignments.");
    return result;
}

std::string csvName(const std::string& name) {
    std::string quoted = "\"";
    for (char ch : name) {
        if (ch == '"') quoted += '"';
        quoted += ch;
    }
    return quoted + '"';
}

std::size_t lastSeparator(const std::string& path) {
#ifdef _WIN32
    return path.find_last_of("/\\");
#else
    return path.find_last_of('/');
#endif
}

void writeResults(const Json::Value& result, const std::string& outputPath, bool verbose = true) {
    const std::size_t separator = lastSeparator(outputPath);
    const std::string directory = separator == std::string::npos ? "" : outputPath.substr(0, separator + 1);
    std::string filename = separator == std::string::npos ? outputPath : outputPath.substr(separator + 1);
#ifdef _WIN32
    std::transform(filename.begin(), filename.end(), filename.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
#endif
    if (filename == "agent_assignments.txt" || filename == "agent_1_assignment.txt" ||
        filename == "agent_assignments.csv") {
        throw std::runtime_error("Assignment filenames are reserved; use --output fan-result.txt.");
    }
    const Json::Value& plan = result["plan"];
    std::map<std::string, Json::Value> portals;
    for (const auto& portal : plan["portals"]) portals.emplace(portal["ref"].asString(), portal);
    const std::string textHeader =
        "Link = the current link number\n"
        "Agent = the person making this link\n"
        "# = portal number in Plan JSON portals\n"
        "Link Origin/Destination = portal name\n\n"
        "Link ; Agent ;   # ; Link Origin\n"
        "                 # ; Link Destination\n\n";
    std::ostringstream rows, csv;
    csv << "LinkNum,Agent,OriginNum,OriginName,DestinationNum,DestinationName\n";
    for (const auto& step : plan["steps"]) {
        const Json::Value& origin = portals.at(step["from"].asString());
        const Json::Value& destination = portals.at(step["to"].asString());
        const int link = step["step"].asInt();
        rows << std::setw(4) << link << " ;     1 ; " << std::setw(3) << origin["number"].asInt()
             << " ; " << origin["name"].asString() << '\n'
             << "             ; " << std::setw(3) << destination["number"].asInt()
             << " : " << destination["name"].asString() << "\n\n";
        csv << link << ",1," << origin["number"].asInt() << ',' << csvName(origin["name"].asString())
            << ',' << destination["number"].asInt() << ',' << csvName(destination["name"].asString()) << '\n';
    }
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    std::ostringstream report;
    report << "Bookmarks JSON:\n" << Json::writeString(writer, result["bookmarks"]) << "\n\n"
           << "DrawTools JSON:\n" << Json::writeString(writer, result["drawtools"]) << "\n\n"
           << "Plan JSON:\n" << Json::writeString(writer, plan) << '\n';
    const std::vector<std::pair<std::string, std::string>> assignments = {
        {directory + "agent_assignments.txt", "Agent Linking Assignments: links should be made in this order\n\n" + textHeader + rows.str()},
        {directory + "agent_1_assignment.txt", "Agent 1 Linking Assignment: links should be made in this order\n\n" + textHeader + rows.str()},
        {directory + "agent_assignments.csv", csv.str()}
    };
    // A UTF-8 byte bound is conservative relative to Overlay's 5M Java-char
    // bound. With <=1000 portals, link counts are already below its 10K cap.
    for (const auto& file : assignments) if (file.second.size() > 5000000) {
        throw std::runtime_error("Overlay assignment exceeds 5,000,000 bytes; shorten portal names.");
    }
    fanfield::files::write(outputPath, report.str());
    for (const auto& file : assignments) fanfield::files::write(file.first, file.second);
    if (verbose) for (const auto& file : assignments) std::cout << "Overlay: " << file.first << '\n';
}

void usage() {
    std::cout << "Usage: fan-choose [--input maxfield-portals.txt] --anchor-id N [--output fan-result.txt]\n"
                 "       fan-choose --input maxfield-portals.txt --list-portals\n"
                 "Text input: Maxfield Portal Exporter name; Intel URL; optional keys; optional SBUL.\n"
                 "Portal IDs start at 0 and follow Portal rows; comments and EXISTING_LINK do not count.\n"
                 "Retained links must fit the open fan and are excluded from new assignments.\n"
                 "Bookmarks JSON is also accepted: --anchor GUID, or the sole portal in idA.\n"
                 "Output sections: Bookmarks JSON, DrawTools JSON, Plan JSON.\n"
                 "Also writes agent_assignments.txt, agent_1_assignment.txt and\n"
                 "agent_assignments.csv beside the report (single Agent 1).\n"
                 "Use a separate output directory for each plan.\n";
}
} // namespace

Json::Value fanfield::inspect(const std::string& inputPath) {
    const Input input = readInput(inputPath, "", -1, true);
    Json::Value result(Json::objectValue);
    result["inputFormat"] = input.maxfield ? "maxfield" : "bookmarks";
    result["existingLinkCount"] = static_cast<int>(input.existingLinks.size());
    result["suggestedAnchorId"] = -1;
    result["portals"] = Json::Value(Json::arrayValue);
    for (const auto& portal : input.portals) {
        Json::Value entry(Json::objectValue);
        entry["id"] = portal.inputId;
        entry["name"] = overlayName(portal);
        entry["lat"] = portal.lat;
        entry["lng"] = portal.lng;
        entry["latlng"] = portal.latlng;
        entry["keys"] = portal.keys;
        entry["sbul"] = portal.sbul;
        if (portal.guid == input.anchorGuid) result["suggestedAnchorId"] = portal.inputId;
        result["portals"].append(entry);
    }
    return result;
}

Json::Value fanfield::preview(const std::string& inputPath, int anchorId) {
    if (anchorId < 0) throw std::runtime_error("Select an anchor first.");
    const Input input = readInput(inputPath, "", anchorId, false);
    return makeResult(input, solve(input));
}

void fanfield::exportPlan(const Json::Value& result, const std::string& outputPath) {
    writeResults(result, outputPath, false);
}

int fanfield::runCli(int argc, char** argv) {
    try {
        std::string inputPath = "maxfield-portals.txt", outputPath = "fan-result.txt", anchorGuid;
        int anchorId = -1;
        bool listing = false;
        for (int i = 1; i < argc; ++i) {
            const std::string option = argv[i];
            if (option == "--help" || option == "-h") { usage(); return 0; }
            if (option == "--list-portals") { listing = true; continue; }
            if (option != "--input" && option != "--output" && option != "--anchor" && option != "--anchor-id") {
                throw std::runtime_error("Unknown option: " + option);
            }
            if (i + 1 >= argc || std::string(argv[i + 1]).empty() ||
                std::string(argv[i + 1]).compare(0, 2, "--") == 0) {
                throw std::runtime_error("Missing value for " + option);
            }
            const std::string value = argv[++i];
            if (option == "--input") inputPath = value;
            else if (option == "--output") outputPath = value;
            else if (option == "--anchor-id") anchorId = nonNegativeInteger(value, "Anchor ID");
            else anchorGuid = value;
        }
        if (!anchorGuid.empty() && anchorId >= 0) throw std::runtime_error("Use only one of --anchor and --anchor-id.");
        const Input input = readInput(inputPath, anchorGuid, anchorId, listing);
        if (listing) {
            std::cout << "ID\tName\tLatLng\tKeys\tSBUL\n";
            for (const auto& portal : input.portals) {
                std::cout << portal.inputId << '\t' << overlayName(portal) << '\t' << portal.latlng
                          << '\t' << portal.keys << '\t' << (portal.sbul ? "yes" : "no") << '\n';
            }
            return 0;
        }
        const Fan fan = solve(input);
        const Json::Value result = makeResult(input, fan);
        writeResults(result, outputPath);
        std::cout << "Anchor ID: " << fan.anchor.inputId << " (" << overlayName(fan.anchor) << ")\nFields: " << fan.rays.size() - 1
                  << "\nNew fields: " << result["plan"]["newFieldCount"].asInt()
                  << "\nLinks: " << result["plan"]["linkCount"].asInt()
                  << "\nRetained links: " << input.existingLinks.size()
                  << "\nSkipped coincident portals: " << fan.skippedCoincident
                  << "\nSkipped same-bearing portals: " << fan.skippedSameBearing
                  << "\nResult: " << outputPath << "\n";
        if (input.maxfield) std::cout << "Text input has no Portal GUIDs; use DrawTools JSON for the map.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
}
