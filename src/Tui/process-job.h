#ifndef IFD_PROCESS_JOB_H
#define IFD_PROCESS_JOB_H
#include "../FanField/fan-files.h"
#include <chrono>
#ifndef _WIN32
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#endif

namespace ifd {
// Literal executable/argument/cwd APIs only; Portal names and paths never
// become shell commands. Each legacy algorithm has its own address space.
class ProcessJob {
#ifdef _WIN32
    HANDLE process = nullptr;
#else
    pid_t pid = -1;
#endif
public:
    bool running = false, cancelled = false;
    int exitCode = -1;
    std::chrono::steady_clock::time_point started;
    ProcessJob() = default;
    ProcessJob(const ProcessJob&) = delete;
    ProcessJob& operator=(const ProcessJob&) = delete;
    ~ProcessJob() { cancel(); }
    void start(const std::string& executable, const std::string& cwd,
               const std::string& input, const std::string& log) {
        if (running) throw std::runtime_error("A task is already running.");
        cancelled = false; exitCode = -1;
#ifdef _WIN32
        SECURITY_ATTRIBUTES attributes = {sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        HANDLE in = CreateFileW(fanfield::files::wide(input).c_str(), GENERIC_READ, FILE_SHARE_READ, &attributes, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        HANDLE out = CreateFileW(fanfield::files::wide(log).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &attributes, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (in == INVALID_HANDLE_VALUE || out == INVALID_HANDLE_VALUE) {
            if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
            if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
            throw std::runtime_error("Cannot create task input/log handles.");
        }
        STARTUPINFOW startup = {}; startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = in; startup.hStdOutput = startup.hStdError = out;
        PROCESS_INFORMATION info = {};
        std::wstring command = L"\"" + fanfield::files::wide(executable) + L"\" --tui-batch";
        const bool ok = CreateProcessW(fanfield::files::wide(executable).c_str(), &command[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                      nullptr, fanfield::files::wide(cwd).c_str(), &startup, &info) != 0;
        CloseHandle(in); CloseHandle(out);
        if (!ok) throw std::runtime_error("Cannot start module executable: " + executable);
        process = info.hProcess; CloseHandle(info.hThread);
#else
        const int in = ::open(input.c_str(), O_RDONLY);
        const int out = ::open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (in < 0 || out < 0) { if (in >= 0) ::close(in); if (out >= 0) ::close(out); throw std::runtime_error("Cannot create task input/log handles."); }
        pid = fork();
        if (pid == 0) {
            setpgid(0, 0);
            if (chdir(cwd.c_str()) || dup2(in, STDIN_FILENO) < 0 || dup2(out, STDOUT_FILENO) < 0 || dup2(out, STDERR_FILENO) < 0) _exit(126);
            ::close(in); ::close(out);
            execl(executable.c_str(), executable.c_str(), "--tui-batch", static_cast<char*>(nullptr)); _exit(127);
        }
        ::close(in); ::close(out);
        if (pid < 0) throw std::runtime_error("Cannot fork module task.");
        setpgid(pid, pid);
#endif
        running = true; started = std::chrono::steady_clock::now();
    }
    bool poll() {
        if (!running) return false;
#ifdef _WIN32
        if (WaitForSingleObject(process, 0) != WAIT_OBJECT_0) return false;
        DWORD code = 1; GetExitCodeProcess(process, &code); exitCode = static_cast<int>(code);
        CloseHandle(process); process = nullptr;
#else
        int status = 0;
        const pid_t result = waitpid(pid, &status, WNOHANG);
        if (!result || (result < 0 && errno == EINTR)) return false;
        exitCode = result < 0 ? 1 : WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        pid = -1;
#endif
        running = false; return true;
    }
    void cancel() {
        if (!running) return;
#ifdef _WIN32
        TerminateProcess(process, 130); WaitForSingleObject(process, INFINITE);
        CloseHandle(process); process = nullptr;
#else
        kill(-pid, SIGKILL);
        int status;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        pid = -1;
#endif
        exitCode = 130; cancelled = true; running = false;
    }
    long long elapsed() const {
        return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started).count();
    }
};
inline std::string logTail(const std::string& path, long limit = 65536) {
    FILE* file = fanfield::files::open(path, "rb");
    if (!file) return "";
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, size > limit ? size - limit : 0, SEEK_SET);
    std::vector<char> bytes(limit);
    const std::size_t read = std::fread(bytes.data(), 1, bytes.size(), file);
    std::fclose(file);
    return std::string(bytes.data(), read);
}
}
#endif
