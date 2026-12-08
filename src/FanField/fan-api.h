#ifndef FANFIELD_API_H
#define FANFIELD_API_H

#include <string>
#include <json/json.h>

namespace fanfield {
Json::Value inspect(const std::string& inputPath);
Json::Value inspectContent(const std::string& content);
Json::Value preview(const std::string& inputPath, int anchorId, int startId = -1);
Json::Value planGeometry(const Json::Value& document, const Json::Value& drawings,
                         const Json::Value& bookmarks, const std::string& module,
                         int startId = -1, const Json::Value& routeSeed = Json::Value());
void exportPlan(const Json::Value& result, const std::string& outputPath);
int runCli(int argc, char** argv);
}

#endif
