#ifndef FANFIELD_API_H
#define FANFIELD_API_H

#include <string>
#include <json/json.h>

namespace fanfield {
Json::Value inspect(const std::string& inputPath);
Json::Value preview(const std::string& inputPath, int anchorId);
void exportPlan(const Json::Value& result, const std::string& outputPath);
int runCli(int argc, char** argv);
}

#endif
