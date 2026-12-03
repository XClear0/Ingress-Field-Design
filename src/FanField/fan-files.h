#ifndef FANFIELD_FILES_H
#define FANFIELD_FILES_H

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <direct.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fanfield { namespace files {
#ifdef _WIN32
inline std::wstring wide(const std::string& text) {
    if (text.empty()) return L"";
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (!count) throw std::runtime_error("Invalid UTF-8 path.");
    std::wstring result(count, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), &result[0], count);
    return result;
}
inline std::string utf8(const std::wstring& text) {
    if (text.empty()) return "";
    const int count = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(count, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &result[0], count, nullptr, nullptr);
    return result;
}
#endif
inline std::vector<std::string> commandLine(int argc, char** argv) {
#ifdef _WIN32
    int count = 0;
    LPWSTR* values = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!values) throw std::runtime_error("Cannot read command line.");
    std::vector<std::string> result;
    for (int i = 0; i < count; ++i) result.push_back(utf8(values[i]));
    LocalFree(values);
    (void)argc; (void)argv;
    return result;
#else
    return std::vector<std::string>(argv, argv + argc);
#endif
}
inline FILE* open(const std::string& path, const char* mode) {
#ifdef _WIN32
    return _wfopen(wide(path).c_str(), wide(mode).c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}
inline std::string read(const std::string& path) {
    FILE* file = open(path, "rb");
    if (!file) throw std::runtime_error("Cannot open input: " + path);
    std::string result;
    char buffer[8192];
    std::size_t count;
    while ((count = std::fread(buffer, 1, sizeof(buffer), file))) result.append(buffer, count);
    const bool failed = std::ferror(file) != 0;
    std::fclose(file);
    if (failed) throw std::runtime_error("Failed to read input: " + path);
    return result;
}
inline void write(const std::string& path, const std::string& contents) {
    FILE* file = open(path, "wb");
    if (!file) throw std::runtime_error("Cannot open output: " + path);
    const bool failed = std::fwrite(contents.data(), 1, contents.size(), file) != contents.size();
    const bool closeFailed = std::fclose(file) != 0;
    if (failed || closeFailed) throw std::runtime_error("Failed to write output: " + path);
}
inline std::string normalized(std::string path) {
#ifdef _WIN32
    std::replace(path.begin(), path.end(), '\\', '/');
#endif
    return path;
}
inline std::string absolute(const std::string& path) {
#ifdef _WIN32
    const std::wstring input = wide(path);
    const DWORD size = GetFullPathNameW(input.c_str(), 0, nullptr, nullptr);
    if (!size) throw std::runtime_error("Invalid path: " + path);
    std::wstring buffer(size, L'\0');
    const DWORD written = GetFullPathNameW(input.c_str(), size, &buffer[0], nullptr);
    if (!written || written >= size) throw std::runtime_error("Invalid path: " + path);
    buffer.resize(written);
    return normalized(utf8(buffer));
#else
    if (path.empty()) throw std::runtime_error("Path is empty.");
    std::string input = path;
    if (input[0] != '/') {
        char* cwd = getcwd(nullptr, 0);
        if (!cwd) throw std::runtime_error("Cannot read working directory.");
        input = std::string(cwd) + '/' + path;
        std::free(cwd);
    }
    std::vector<std::string> parts;
    std::size_t begin = 0;
    while (begin < input.size()) {
        const auto end = input.find('/', begin);
        const auto part = input.substr(begin, end == std::string::npos ? end : end - begin);
        if (part == "..") { if (!parts.empty()) parts.pop_back(); }
        else if (!part.empty() && part != ".") parts.push_back(part);
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    std::string result;
    for (const auto& part : parts) result += '/' + part;
    return result.empty() ? "/" : result;
#endif
}
inline std::string parent(const std::string& path) {
    const std::string value = normalized(path);
    const auto separator = value.find_last_of('/');
    if (separator == std::string::npos) return ".";
    if (!separator) return "/";
#ifdef _WIN32
    if (separator == 2 && value[1] == ':') return value.substr(0, 3);
#endif
    return value.substr(0, separator);
}
inline std::string filename(const std::string& path) {
    const std::string value = normalized(path);
    const auto separator = value.find_last_of('/');
    return separator == std::string::npos ? value : value.substr(separator + 1);
}
inline std::string join(const std::string& directory, const std::string& name) {
    return directory + (directory.empty() || directory.back() == '/' || directory.back() == '\\' ? "" : "/") + name;
}
inline std::string executableDirectory(const std::string& argument) {
#ifdef _WIN32
    std::vector<wchar_t> buffer(32768);
    const DWORD count = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (count && count < buffer.size()) return parent(utf8(std::wstring(buffer.data(), count)));
#else
    char buffer[4096];
    const ssize_t count = readlink("/proc/self/exe", buffer, sizeof(buffer));
    if (count > 0 && static_cast<std::size_t>(count) < sizeof(buffer)) return parent(std::string(buffer, count));
#endif
    return parent(absolute(argument));
}
inline bool exists(const std::string& path) {
#ifdef _WIN32
    return GetFileAttributesW(wide(path).c_str()) != INVALID_FILE_ATTRIBUTES;
#else
    struct stat value;
    return stat(path.c_str(), &value) == 0;
#endif
}
inline bool directory(const std::string& path) {
#ifdef _WIN32
    const DWORD value = GetFileAttributesW(wide(path).c_str());
    return value != INVALID_FILE_ATTRIBUTES && (value & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat value;
    return stat(path.c_str(), &value) == 0 && S_ISDIR(value.st_mode);
#endif
}
inline void makeDirectories(const std::string& path) {
    if (directory(path)) return;
    if (exists(path)) throw std::runtime_error("Output path is a file: " + path);
    const std::string ancestor = parent(path);
    if (ancestor == path) throw std::runtime_error("Cannot create directory: " + path);
    makeDirectories(ancestor);
#ifdef _WIN32
    const bool created = CreateDirectoryW(wide(path).c_str(), nullptr) != 0;
#else
    const bool created = mkdir(path.c_str(), 0777) == 0;
#endif
    if (!created && !directory(path)) throw std::runtime_error("Cannot create directory: " + path);
}
struct Entry { std::string name, path; bool directory; };
inline std::vector<Entry> list(const std::string& path) {
    std::vector<Entry> entries;
#ifdef _WIN32
    WIN32_FIND_DATAW data;
    HANDLE search = FindFirstFileW(wide(join(path, "*")).c_str(), &data);
    if (search == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot browse directory: " + path);
    do {
        const std::string name = utf8(data.cFileName);
        if (name != "." && name != "..") entries.push_back({name, join(path, name), (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0});
    } while (FindNextFileW(search, &data));
    FindClose(search);
#else
    DIR* search = opendir(path.c_str());
    if (!search) throw std::runtime_error("Cannot browse directory: " + path);
    while (dirent* entry = readdir(search)) {
        const std::string name = entry->d_name;
        if (name != "." && name != "..") entries.push_back({name, join(path, name), directory(join(path, name))});
    }
    closedir(search);
#endif
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.directory != b.directory ? a.directory > b.directory : a.name < b.name;
    });
    return entries;
}
} }
#endif
