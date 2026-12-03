#include "fan-api.h"
#include "fan-files.h"
#include <iostream>

int main(int argc, char** argv) {
    try {
        auto arguments = fanfield::files::commandLine(argc, argv);
        std::vector<char*> raw;
        for (auto& argument : arguments) raw.push_back(&argument[0]);
        raw.push_back(nullptr);
        return fanfield::runCli(static_cast<int>(arguments.size()), raw.data());
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n'; return 1;
    }
}
