#ifndef IFD_LEGACY_BATCH_H
#define IFD_LEGACY_BATCH_H
#include <cstdlib>
#include <cstring>
namespace ifd {
inline bool& batchMode() { static bool value = false; return value; }
inline void initBatch(int argc, char** argv) { batchMode() = argc == 2 && std::strcmp(argv[1], "--tui-batch") == 0; }
inline void clearScreen() { if (!batchMode()) std::system("cls"); }
}
#endif
