#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <numeric>
#include <queue>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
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
    Json::Value sourcePlan;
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

Input readContent(std::string content, const std::string& requestedAnchor, int anchorId, bool listing) {
    if (content.compare(0, 3, "\xef\xbb\xbf") == 0) content.erase(0, 3);
    content.erase(std::remove(content.begin(), content.end(), '\r'), content.end());
    content = trim(content);
    const std::size_t planHeader = content.find("Plan JSON:\n");
    if (planHeader != std::string::npos) content = trim(content.substr(planHeader + 11));
    // The common Plan JSON is also a lossless Portal input, including keys,
    // retained links and structural labels when real GUIDs are unavailable.
    if (!content.empty() && content[0] == '{') {
        Json::Value value; Json::CharReaderBuilder reader; std::string errors;
        Json::CharReaderBuilder::strictMode(&reader.settings_);reader["allowComments"]=false;reader["allowTrailingCommas"]=false;
        std::istringstream stream(content);
        if (Json::parseFromStream(reader, stream, &value, &errors)) {
            if (value["plan"].isObject()) value = value["plan"];
            if (value["portals"].isArray()) {
                Input input; input.sourcePlan = value;
                const auto& entries = value["portals"];
                if (entries.empty() || entries.size() > maxPortals) throw std::runtime_error("Plan input needs 1-1000 Portals.");
                input.portals.resize(entries.size());
                std::set<int> ids,numbers; std::map<std::string,int> refs;
                for (const auto& entry : entries) {
                    const int id = entry["inputId"].asInt();
                    if(!entry["inputId"].isInt() || !entry["number"].isInt() || entry["number"].asInt()<0 || entry["number"].asInt()>=static_cast<int>(entries.size()) || !numbers.insert(entry["number"].asInt()).second) throw std::runtime_error("Invalid or repeated Plan Portal number.");
                    const std::string ref = entry["ref"].asString();
                    if (id < 0 || id >= static_cast<int>(entries.size()) || !ids.insert(id).second || ref.empty() || refs.count(ref)) throw std::runtime_error("Invalid or repeated Plan Portal ID/ref.");
                    Json::Value record; record["guid"] = ref; record["label"] = entry["name"]; record["latlng"] = entry["latlng"];
                    Portal portal = readPortal(record); portal.inputId = id;
                    portal.realGuid = entry["guid"].isString() && !entry["guid"].asString().empty();
                    if(!entry["keysAvailable"].isInt()) throw std::runtime_error("Plan key inventory must be an integer.");
                    portal.keys = entry["keysAvailable"].asInt();
                    if (portal.keys < 0) throw std::runtime_error("Negative key inventory in Plan input.");
                    portal.keysProvided = entry["keysProvided"].asBool(); portal.sbul = entry["sbul"].asBool();
                    input.portals[id] = portal; refs[ref] = id;
                    if (!portal.realGuid) input.maxfield = true;
                }
                std::set<std::pair<int,int>> seen;
                for (const auto& link : value["existingLinks"]) {
                    const std::string a = link["from"].asString(), b = link["to"].asString();
                    if (!refs.count(a) || !refs.count(b) || a == b || !seen.insert(std::minmax(refs[a],refs[b])).second) throw std::runtime_error("Invalid retained link in Plan input.");
                    input.existingLinks.push_back({refs[a],refs[b]});
                }
                if (!listing) {
                    if (anchorId >= static_cast<int>(entries.size())) throw std::runtime_error("Anchor ID is out of range.");
                    input.anchorGuid = anchorId >= 0 ? input.portals[anchorId].guid : !requestedAnchor.empty() ? requestedAnchor : value["anchorRef"].asString();
                    if (!refs.count(input.anchorGuid)) throw std::runtime_error("Choose an anchor with --anchor-id N.");
                }
                return input;
            }
        }
    }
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

Input readInput(const std::string& path, const std::string& requestedAnchor, int anchorId, bool listing) {
    return readContent(fanfield::files::read(path), requestedAnchor, anchorId, listing);
}

#include "fan-ap.h"
#include "execution-plan.h"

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
    plan["allPortalsConnectedToAnchor"] = true;
    plan["mandatoryAnchorLinkCount"] = static_cast<int>(fan.rays.size());
    plan["optimizationObjective"] = "new_link_and_field_ap";
    plan["apPerLink"] = linkAP;
    plan["apPerField"] = fieldAP;
    plan["ap"] = Json::Int64(fan.ap);
    plan["apUpperBound"] = Json::Int64(fan.upperAP);
    plan["apGap"] = Json::Int64(fan.upperAP - fan.ap);
    plan["optimal"] = fan.optimal;
    plan["optimizationStatus"] = fan.optimal ? "proven_optimal" : "best_found";
    plan["candidatesEvaluated"] = fan.candidates;
    plan["totalLinkUpperBound"] = fan.edgeUpper;
    plan["totalFieldUpperBound"] = fan.fieldUpper;
    plan["unavoidableNullFieldCount"] = fan.forcedFieldLoss;
    plan["existingLinkCount"] = static_cast<int>(input.existingLinks.size());
    plan["spanDegrees"] = fan.span * 180 / pi;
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
    const auto addField = [&](const Triangle& triangle) {
        Json::Value field(Json::arrayValue);
        for (int id : triangle) field.append(input.portals[id].guid);
        plan["fields"].append(field);
    };
    for (const auto& field : fan.initialFields) addField(field);
    plan["existingFieldCount"] = static_cast<int>(fan.initialFields.size());
    int newFields = 0;
    for (std::size_t i = 0; i < fan.order.size(); ++i) {
        const Edge edge = fan.order[i];
        const Portal& from = input.portals[fan.origins[i]];
        const Portal& to = input.portals[edge.first == from.inputId ? edge.second : edge.first];
        ++outgoing[from.inputId];
        drawLink(from, to, "#0099FF");
        Json::Value step(Json::objectValue);
        step["step"] = static_cast<int>(plan["steps"].size()) + 1;
        step["from"] = from.guid;
        step["to"] = to.guid;
        const int closed = static_cast<int>(fan.made[i].size());
        for (const auto& field : fan.made[i]) addField(field);
        newFields += closed;
        step["closesField"] = closed > 0;
        step["fieldCount"] = closed;
        step["ap"] = linkAP + fieldAP * closed;
        plan["steps"].append(step);
        const int keys = plan["keyRequirements"][to.guid].asInt();
        plan["keyRequirements"][to.guid] = keys + 1;
        const double distance = earthRadiusKm * std::atan2(length(cross(from.position, to.position)), dot(from.position, to.position));
        plan["totalLinkDistanceKm"] = plan["totalLinkDistanceKm"].asDouble() + distance;
    }
    plan["newFieldCount"] = newFields;
    plan["fieldCount"] = static_cast<int>(fan.initialFields.size()) + newFields;
    for (std::size_t i = 0; i < fan.rays.size(); ++i) {
        const Portal& portal = fan.rays[i].portal;
        std::ostringstream key;
        key.width(4); key.fill('0'); key << i + 1;
        if (portal.realGuid) bookmarks["portals"]["idOthers"]["bkmrk"][key.str()] = bookmark(portal);
        addPlanPortal(portal, numbers[portal.inputId]);
        plan["portalOrder"].append(portal.guid);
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

void fillExecution(Json::Value& result,const Input& input,const ExecutionGeometry& geometry,const Fan& execution,const WalkingResult& walking) {
    auto& plan=result["plan"];
    std::vector<int> numbers(input.portals.size(),-1);
    for(const auto& p:plan["portals"]) numbers[p["inputId"].asInt()]=p["number"].asInt();
    std::map<std::string,int> byRef;
    for(const auto& p:input.portals) byRef[p.guid]=p.inputId;
    plan["steps"]=Json::Value(Json::arrayValue);plan["fields"]=Json::Value(Json::arrayValue);
    plan["keyRequirements"]=Json::Value(Json::objectValue);result["drawtools"]=Json::Value(Json::arrayValue);
    plan["totalLinkDistanceKm"]=0.;
    const auto draw=[&](int a,int b,const char* color){Json::Value line;line["type"]="polyline";line["color"]=color;line["latLngs"].append(point(input.portals[a]));line["latLngs"].append(point(input.portals[b]));result["drawtools"].append(line);};
    for(auto e:input.existingLinks) draw(e.first,e.second,"#FF9900");
    const auto field=[&](const Triangle& t){Json::Value value(Json::arrayValue);for(int p:t) value.append(input.portals[p].guid);plan["fields"].append(value);};
    for(const auto& t:execution.initialFields) field(t);
    int newFields=0;
    for(std::size_t i=0;i<execution.order.size();++i) {
        const auto edge=execution.order[i];const int a=execution.origins[i],b=edge.first==a ? edge.second:edge.first;
        Json::Value step;step["step"]=static_cast<int>(i)+1;step["from"]=input.portals[a].guid;step["to"]=input.portals[b].guid;
        step["fieldCount"]=static_cast<int>(execution.made[i].size());step["closesField"]=!execution.made[i].empty();step["ap"]=linkAP+fieldAP*step["fieldCount"].asInt();
        plan["steps"].append(step);newFields+=step["fieldCount"].asInt();for(const auto& t:execution.made[i]) field(t);
        const std::string ref=input.portals[b].guid;plan["keyRequirements"][ref]=plan["keyRequirements"][ref].asInt()+1;
        plan["totalLinkDistanceKm"]=plan["totalLinkDistanceKm"].asDouble()+geometry.distanceMeters(edge)/1000.;draw(a,b,"#0099FF");
    }
    plan["linkCount"]=static_cast<int>(execution.order.size());plan["newFieldCount"]=newFields;
    plan["existingFieldCount"]=static_cast<int>(execution.initialFields.size());plan["fieldCount"]=newFields+static_cast<int>(execution.initialFields.size());
    plan["ap"]=Json::Int64(execution.ap);
    const auto& requiredKeys=static_cast<const Json::Value&>(plan)["keyRequirements"];
    for(auto& p:plan["portals"]) {const int required=requiredKeys[p["ref"].asString()].asInt();p["keysRequired"]=required;p["keysToFarm"]=std::max(0,required-p["keysAvailable"].asInt());}
    auto& route=plan["walkingRoute"];route=Json::Value(Json::objectValue);
    route["distanceModel"]="great_circle";route["optimization"]="precedence_greedy_and_2opt";route["optimal"]=false;
    route["keyCollection"]="before_linking";route["returnToStart"]=false;route["startInputId"]=walking.start>=0 ? Json::Value(walking.start):Json::Value();
    route["baselineDistanceKm"]=walking.baseline;route["distanceKm"]=walking.distance;route["savedDistanceKm"]=std::max(0.,walking.baseline-walking.distance);route["candidatesEvaluated"]=walking.candidates;
    route["visits"]=Json::Value(Json::arrayValue);route["baselineVisitOrder"]=Json::Value(Json::arrayValue);
    for(int p:walking.baselineRoute) route["baselineVisitOrder"].append(input.portals[p].guid);
    int previous=-1;double cumulative=0;
    const auto visit=[&](int id,int keys,int step){
        const bool merge=previous==id && !route["visits"].empty();
        if(!merge) {
            const auto& p=input.portals[id];Json::Value entry;entry["visit"]=static_cast<int>(route["visits"].size())+1;entry["portal"]=p.guid;entry["portalNumber"]=numbers[id];entry["inputId"]=id;entry["name"]=overlayName(p);entry["lat"]=p.lat;entry["lng"]=p.lng;
            const double distance=previous<0 ? 0.:geometry.distanceMeters(edgeKey(previous,id))/1000.;cumulative+=distance;
            entry["walkFromPreviousKm"]=distance;entry["cumulativeKm"]=cumulative;entry["keysToFarm"]=0;entry["linkSteps"]=Json::Value(Json::arrayValue);route["visits"].append(entry);
        }
        auto& entry=route["visits"][route["visits"].size()-1];entry["keysToFarm"]=entry["keysToFarm"].asInt()+keys;
        if(step>0) {entry["linkSteps"].append(step);plan["steps"][step-1]["visit"]=entry["visit"];}
        previous=id;
    };
    if(walking.start>=0) visit(walking.start,0,0);
    for(int p:walking.farms) visit(p,walking.farmKeys[p],0);
    for(std::size_t i=0;i<execution.order.size();++i) visit(execution.origins[i],0,static_cast<int>(i)+1);
    route["distanceKm"]=cumulative;
    route["savedDistanceKm"]=std::max(0.,walking.baseline-cumulative);
    route["selectedStartInputId"]=route["visits"].empty() ? Json::Value():route["visits"][0]["inputId"];
    route["visitCount"]=static_cast<int>(route["visits"].size());
}

Json::Value fixedLayoutPlan(const Json::Value& document,const Json::Value& drawings,const Json::Value& bookmarks,const std::string& module,int startId,const Json::Value& seed) {
    const Input input=documentInput(document);const auto edges=drawingEdges(input,drawings);const ExecutionGeometry geometry(input,edges);
    Fan execution;
    const int targetFields=static_cast<int>(geometry.triangles(geometry.graph).size());
    std::vector<std::pair<std::string,int>> labels;std::map<std::string,int> ids;
    for(const auto& p:input.portals) ids[p.guid]=p.inputId;
    Json::Value hcfLabels(Json::objectValue);
    bool sourceReused=false;
    if(input.sourcePlan["steps"].isArray()) {
        std::set<Edge> retained,expected,actual;
        for(auto e:input.existingLinks) retained.insert(edgeKey(e.first,e.second));
        for(auto e:edges) if(!retained.count(e)) expected.insert(e);
        std::vector<Edge> sourceOrder;std::vector<int> sourceOrigins;bool valid=true;
        for(const auto& step:input.sourcePlan["steps"]) {
            const auto a=step["from"].asString(),b=step["to"].asString();
            if(!ids.count(a) || !ids.count(b)) {valid=false;break;}
            const auto e=edgeKey(ids[a],ids[b]);sourceOrder.push_back(e);sourceOrigins.push_back(ids[a]);actual.insert(e);
        }
        if(valid && actual==expected && actual.size()==sourceOrder.size()) sourceReused=replay(geometry,sourceOrder,execution,&sourceOrigins);
    }
    if(bookmarks["portals"].isObject()) for(const auto& folder:bookmarks["portals"].getMemberNames()) {
        const auto& entries=bookmarks["portals"][folder]["bkmrk"];
        if(!entries.isObject()) continue;
        for(const auto& key:entries.getMemberNames()) {
            const std::string ref=entries[key]["guid"].asString();
            if(ids.count(ref) && key.size()>1 && key[0]>='A' && key[0]<='G' && key.find_first_not_of("0123456789",1)==std::string::npos) {labels.push_back({key,ids[ref]});hcfLabels[key]=ref;}
        }
    }
    // HCF's inside-first vertex order is an additional scheduling seed.
    if(!labels.empty() && !(sourceReused && module=="single")) {
        std::sort(labels.begin(),labels.end(),[](const std::pair<std::string,int>& a,const std::pair<std::string,int>& b){return a.first[0]!=b.first[0] ? a.first[0]>b.first[0]:a.first<b.first;});
        std::vector<int> rank(geometry.n,0);for(std::size_t i=0;i<labels.size();++i) rank[labels[i].second]=static_cast<int>(i);
        std::set<Edge> retained;for(auto e:input.existingLinks) retained.insert(edgeKey(e.first,e.second));
        std::vector<Edge> order;for(auto e:edges) if(!retained.count(e)) order.push_back(e);
        std::sort(order.begin(),order.end(),[&](Edge a,Edge b){const int x=std::max(rank[a.first],rank[a.second]),y=std::max(rank[b.first],rank[b.second]);return x!=y ? x<y:a<b;});
        replay(geometry,order,execution);
    }
    for(int mode=0;mode<10 && !(sourceReused && module=="single");++mode) {
        replay(geometry,executionOrder(geometry,edges,mode),execution);
        int fields=static_cast<int>(execution.initialFields.size());for(const auto& made:execution.made) fields+=static_cast<int>(made.size());
        if(fields==targetFields) break;
    }
    if(execution.ap<0 || execution.order.empty()) throw std::runtime_error("No executable new-link plan for this layout under retained fields and outgoing capacity.");
    int actualFields=static_cast<int>(execution.initialFields.size());for(const auto& made:execution.made) actualFields+=static_cast<int>(made.size());
    if((module=="hcf" || module=="morekeys" || module=="reswue" || module=="single") && hcfLabels.isMember("A1") && actualFields!=targetFields) throw std::runtime_error("This candidate cannot form every requested HCF field with the retained links.");
    Json::Value result;auto& plan=result["plan"];plan["schemaVersion"]=2;plan["module"]=module;plan["inputFormat"]=input.maxfield ? "maxfield":"bookmarks";
    plan["sourceExecutionReused"]=sourceReused;
    plan["bookmarksAvailable"]=!input.maxfield;plan["agentNumber"]=1;plan["inputPortalCount"]=static_cast<int>(input.portals.size());plan["selectedPortalCount"]=static_cast<int>(std::count(geometry.active.begin(),geometry.active.end(),true));
    plan["anchorGuid"]=Json::Value();plan["anchorRef"]=Json::Value();plan["anchorInputId"]=Json::Value();plan["allPortalsConnectedToAnchor"]=false;
    plan["existingLinks"]=Json::Value(Json::arrayValue);plan["existingLinkCount"]=static_cast<int>(input.existingLinks.size());plan["portalOrder"]=Json::Value(Json::arrayValue);
    std::vector<int> numbers(input.portals.size());std::iota(numbers.begin(),numbers.end(),0);
    for(const auto& p:document["sourcePlan"]["portals"]) numbers[p["inputId"].asInt()]=p["number"].asInt();
    for(const auto& p:input.portals) {
        Json::Value record;record["number"]=numbers[p.inputId];record["inputId"]=p.inputId;record["ref"]=p.guid;record["guid"]=p.realGuid ? Json::Value(p.guid):Json::Value();record["name"]=overlayName(p);record["latlng"]=p.latlng;
        record["keysAvailable"]=p.keys;record["keysProvided"]=p.keysProvided;record["sbul"]=p.sbul;record["selected"]=geometry.active[p.inputId];plan["portals"].append(record);if(geometry.active[p.inputId]) plan["portalOrder"].append(p.guid);
    }
    for(auto e:input.existingLinks) {Json::Value record;record["from"]=input.portals[e.first].guid;record["to"]=input.portals[e.second].guid;record["fromNumber"]=numbers[e.first];record["toNumber"]=numbers[e.second];plan["existingLinks"].append(record);}
    plan["apPerLink"]=linkAP;plan["apPerField"]=fieldAP;
    const long long bound=static_cast<long long>(execution.order.size())*linkAP+static_cast<long long>(targetFields-execution.initialFields.size())*fieldAP;
    plan["apUpperBound"]=Json::Int64(bound);plan["apGap"]=Json::Int64(bound-execution.ap);plan["optimal"]=bound==execution.ap;plan["apUpperBoundScope"]="selected_layout";plan["optimizationStatus"]=bound==execution.ap ? "proven_for_selected_layout":"best_found";
    result["bookmarks"]=Json::Value(Json::objectValue);
    if(!input.maxfield && bookmarks.isObject()) result["bookmarks"]=bookmarks;
    else {result["bookmarks"]["portals"]["idOthers"]["label"]="Selected Portals";result["bookmarks"]["portals"]["idOthers"]["state"]=0;result["bookmarks"]["portals"]["idOthers"]["bkmrk"]=Json::Value(Json::objectValue);}
    result["bookmarks"]["maps"]["idOthers"]["label"]="Others";result["bookmarks"]["maps"]["idOthers"]["state"]=0;result["bookmarks"]["maps"]["idOthers"]["bkmrk"]=Json::Value(Json::objectValue);
    if(!input.maxfield) {
        std::set<std::string> included;
        for(const auto& folder:result["bookmarks"]["portals"].getMemberNames()) for(const auto& value:result["bookmarks"]["portals"][folder]["bkmrk"]) if(value["guid"].isString()) included.insert(value["guid"].asString());
        for(const auto& p:input.portals) if(geometry.active[p.inputId] && !included.count(p.guid)) result["bookmarks"]["portals"]["idOthers"]["bkmrk"]["retained-"+std::to_string(p.inputId)]=bookmark(p);
    }
    if(!hcfLabels.empty()) {plan["structure"]="hcf";plan["hcfLabels"]=hcfLabels;}
    const WalkingResult walking=optimizeWalking(geometry,execution,startId,seed);
    fillExecution(result,input,geometry,execution,walking);return result;
}

void addFanWalking(Json::Value& result,const Input& input,const Fan& original,int startId) {
    std::vector<Edge> edges=original.order;for(auto e:input.existingLinks) edges.push_back(edgeKey(e.first,e.second));
    ExecutionGeometry geometry(input,edges);Fan execution=original;
    const auto walking=optimizeWalking(geometry,execution,startId);
    result["plan"]["schemaVersion"]=2;result["plan"]["module"]="fan";result["plan"]["apUpperBoundScope"]="all_portals_fixed_anchor";
    fillExecution(result,input,geometry,execution,walking);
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
        filename == "agent_assignments.csv" || filename == "walking-route.csv" || filename == "walking-route.txt" || filename == "walking-route.drawtools.json") {
        throw std::runtime_error("Generated filenames are reserved; use --output fan-result.txt.");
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
    std::vector<std::pair<std::string, std::string>> assignments = {
        {directory + "agent_assignments.txt", "Agent Linking Assignments: links should be made in this order\n\n" + textHeader + rows.str()},
        {directory + "agent_1_assignment.txt", "Agent 1 Linking Assignment: links should be made in this order\n\n" + textHeader + rows.str()},
        {directory + "agent_assignments.csv", csv.str()}
    };
    std::ostringstream walkingCsv,walkingText;
    walkingCsv<<"Visit,PortalNum,PortalName,Lat,Lng,KeysToFarm,LinkSteps,WalkFromPreviousKm,CumulativeKm\n";
    walkingText<<"Walking route (great-circle distance estimate; collect missing keys before linking)\n";
    walkingText<<"Distance km: "<<plan["walkingRoute"]["distanceKm"].asDouble()<<"; baseline km: "<<plan["walkingRoute"]["baselineDistanceKm"].asDouble()<<"\n\n";
    Json::Value routeLine;routeLine["type"]="polyline";routeLine["color"]="#33CC66";routeLine["latLngs"]=Json::Value(Json::arrayValue);
    for(const auto& visit:plan["walkingRoute"]["visits"]) {
        std::ostringstream steps;bool first=true;
        for(const auto& step:visit["linkSteps"]) {if(!first) steps<<' ';steps<<step.asInt();first=false;}
        walkingCsv<<visit["visit"].asInt()<<','<<visit["portalNumber"].asInt()<<','<<csvName(visit["name"].asString())<<','<<std::setprecision(12)<<visit["lat"].asDouble()<<','<<visit["lng"].asDouble()<<','<<visit["keysToFarm"].asInt()<<','<<csvName(steps.str())<<','<<visit["walkFromPreviousKm"].asDouble()<<','<<visit["cumulativeKm"].asDouble()<<'\n';
        walkingText<<visit["visit"].asInt()<<". #"<<visit["portalNumber"].asInt()<<' '<<visit["name"].asString()<<" | farm "<<visit["keysToFarm"].asInt()<<" | links "<<steps.str()<<" | cumulative km "<<visit["cumulativeKm"].asDouble()<<'\n';
        Json::Value point;point["lat"]=visit["lat"];point["lng"]=visit["lng"];routeLine["latLngs"].append(point);
    }
    Json::Value routeDrawing(Json::arrayValue);if(routeLine["latLngs"].size()>1) routeDrawing.append(routeLine);
    assignments.push_back({directory+"walking-route.csv",walkingCsv.str()});
    assignments.push_back({directory+"walking-route.txt",walkingText.str()});
    assignments.push_back({directory+"walking-route.drawtools.json",Json::writeString(writer,routeDrawing)});
    // Protect every input from every generated sibling file, including route seeds.
    std::vector<std::string> targets={outputPath};for(const auto& file:assignments) targets.push_back(file.first);
    for(const auto& source:plan["sourcePaths"]) for(const auto& target:targets) {
        std::string a=fanfield::files::absolute(source.asString()),b=fanfield::files::absolute(target);
#ifdef _WIN32
        const auto lowercase=[](unsigned char c){return static_cast<char>(std::tolower(c));};
        std::transform(a.begin(),a.end(),a.begin(),lowercase);std::transform(b.begin(),b.end(),b.begin(),lowercase);
#endif
        if(a==b) throw std::runtime_error("Output would overwrite an input file; choose another directory.");
    }
    // A UTF-8 byte bound is conservative relative to Overlay's 5M Java-char
    // bound. With <=1000 portals, link counts are already below its 10K cap.
    for (const auto& file : assignments) if (file.second.size() > 5000000) {
        throw std::runtime_error("Overlay assignment exceeds 5,000,000 bytes; shorten portal names.");
    }
    fanfield::files::write(outputPath, report.str());
    for (const auto& file : assignments) fanfield::files::write(file.first, file.second);
    if (verbose) for (const auto& file : assignments) std::cout << (fanfield::files::filename(file.first).compare(0,13,"walking-route")==0 ? "Walking route: ":"Overlay: ") << file.first << '\n';
}

void usage() {
    std::cout << "Usage: fan-choose [--input maxfield-portals.txt] --anchor-id N [--output fan-result.txt]\n"
                 "       fan-choose --input maxfield-portals.txt --list-portals\n"
                 "Text input: Maxfield Portal Exporter name; Intel URL; optional keys; optional SBUL.\n"
                 "Portal IDs start at 0 and follow Portal rows; comments and EXISTING_LINK do not count.\n"
                 "All Portals must connect to the anchor; maximize 313/link + 1250/field AP.\n"
                 "Retained links are preserved and excluded from new assignments and AP.\n"
                 "Bookmarks JSON is also accepted: --anchor GUID, or the sole portal in idA.\n"
                 "Output sections: Bookmarks JSON, DrawTools JSON, Plan JSON.\n"
                 "Also writes agent_assignments.txt, agent_1_assignment.txt and\n"
                 "agent_assignments.csv beside the report (single Agent 1).\n"
                 "Also writes walking-route.txt / .csv / .drawtools.json.\n"
                 "--start-id N fixes the walking start; default is a free start.\n"
                 "Use a separate output directory for each plan.\n";
}
} // namespace

Json::Value fanfield::inspect(const std::string& inputPath) {
    return inspectContent(fanfield::files::read(inputPath));
}

Json::Value fanfield::inspectContent(const std::string& content) {
    const Input input = readContent(content, "", -1, true);
    Json::Value result(Json::objectValue);
    result["inputFormat"] = input.maxfield ? "maxfield" : "bookmarks";
    result["existingLinkCount"] = static_cast<int>(input.existingLinks.size());
    result["suggestedAnchorId"] = -1;
    result["portals"] = Json::Value(Json::arrayValue);
    result["existingLinks"] = Json::Value(Json::arrayValue);
    if(input.sourcePlan.isObject()) result["sourcePlan"]=input.sourcePlan;
    for(auto e:input.existingLinks) {Json::Value link;link["fromId"]=e.first;link["toId"]=e.second;result["existingLinks"].append(link);}
    for (const auto& portal : input.portals) {
        Json::Value entry(Json::objectValue);
        entry["id"] = portal.inputId;
        entry["ref"] = portal.guid;
        entry["guid"] = portal.realGuid ? Json::Value(portal.guid) : Json::Value();
        entry["name"] = overlayName(portal);
        entry["lat"] = portal.lat;
        entry["lng"] = portal.lng;
        entry["latlng"] = portal.latlng;
        entry["keys"] = portal.keys;
        entry["keysProvided"] = portal.keysProvided;
        entry["sbul"] = portal.sbul;
        if (portal.guid == input.anchorGuid) result["suggestedAnchorId"] = portal.inputId;
        result["portals"].append(entry);
    }
    return result;
}

Json::Value fanfield::preview(const std::string& inputPath, int anchorId, int startId) {
    if (anchorId < 0) throw std::runtime_error("Select an anchor first.");
    const Input input = readInput(inputPath, "", anchorId, false);
    const Fan fan=solve(input);Json::Value result=makeResult(input,fan);
    addFanWalking(result,input,fan,startId);result["plan"]["sourcePaths"].append(fanfield::files::absolute(inputPath));return result;
}

Json::Value fanfield::planGeometry(const Json::Value& document,const Json::Value& drawings,const Json::Value& bookmarks,const std::string& module,int startId,const Json::Value& seed) {
    return fixedLayoutPlan(document,drawings,bookmarks,module,startId,seed);
}

void fanfield::exportPlan(const Json::Value& result, const std::string& outputPath) {
    writeResults(result, outputPath, false);
}

int fanfield::runCli(int argc, char** argv) {
    try {
        std::string inputPath = "maxfield-portals.txt", outputPath = "fan-result.txt", anchorGuid;
        int anchorId = -1,startId=-1;
        bool listing = false;
        for (int i = 1; i < argc; ++i) {
            const std::string option = argv[i];
            if (option == "--help" || option == "-h") { usage(); return 0; }
            if (option == "--list-portals") { listing = true; continue; }
            if (option != "--input" && option != "--output" && option != "--anchor" && option != "--anchor-id" && option != "--start-id") {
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
            else if (option == "--start-id") startId = nonNegativeInteger(value, "Start ID");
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
        Json::Value result = makeResult(input, fan);
        addFanWalking(result,input,fan,startId);result["plan"]["sourcePaths"].append(fanfield::files::absolute(inputPath));
        writeResults(result, outputPath);
        std::cout << "Anchor ID: " << fan.anchor.inputId << " (" << overlayName(fan.anchor) << ")\nFields: " << result["plan"]["fieldCount"].asInt()
                  << "\nNew fields: " << result["plan"]["newFieldCount"].asInt()
                  << "\nLinks: " << result["plan"]["linkCount"].asInt()
                  << "\nRetained links: " << input.existingLinks.size()
                  << "\nAll Portals connected to anchor: " << input.portals.size()
                  << "\nAP: " << fan.ap << " / upper bound " << fan.upperAP
                  << " (" << (fan.optimal ? "proven optimal" : "best found; optimum not proven") << ")"
                  << "\nWalking km: "<<result["plan"]["walkingRoute"]["distanceKm"].asDouble()<<" (baseline "<<result["plan"]["walkingRoute"]["baselineDistanceKm"].asDouble()<<")"
                  << "\nResult: " << outputPath << "\n";
        if (input.maxfield) std::cout << "Text input has no Portal GUIDs; use DrawTools JSON for the map.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
}
