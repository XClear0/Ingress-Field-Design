#ifndef FANFIELD_TERMINAL_H
#define FANFIELD_TERMINAL_H

#include "fan-files.h"
#include <iostream>
#include <vector>
#ifndef _WIN32
#include <csignal>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#endif

namespace fanfield { namespace ui {
enum class KeyKind { None, Character, Up, Down, Left, Right, Home, End, PageUp, PageDown,
                     Enter, Escape, Backspace, Clear, Tab, F1, F2, F3, F4, F5, F6, Resize, Quit };
struct Key {
    KeyKind kind;
    std::string text;
    Key(KeyKind value = KeyKind::None, std::string character = "") : kind(value), text(character) {}
};

struct Glyph { std::string text; unsigned code; int width; };
inline std::vector<Glyph> glyphs(const std::string& value) {
    std::vector<Glyph> result;
    for (std::size_t i = 0; i < value.size();) {
        const unsigned char first = static_cast<unsigned char>(value[i]);
        const std::size_t length = first < 0x80 ? 1 : first >= 0xc2 && first <= 0xdf ? 2 :
            first >= 0xe0 && first <= 0xef ? 3 : first >= 0xf0 && first <= 0xf4 ? 4 : 0;
        unsigned code = length == 1 ? first : length ? first & ((1u << (7 - length)) - 1) : '?';
        bool valid = length && i + length <= value.size();
        for (std::size_t j = 1; valid && j < length; ++j) {
            const unsigned char byte = static_cast<unsigned char>(value[i + j]);
            if ((byte & 0xc0) != 0x80) valid = false;
            else code = (code << 6) | (byte & 0x3f);
        }
        if (valid && ((length == 2 && code < 0x80) || (length == 3 && code < 0x800) ||
                      (length == 4 && code < 0x10000) || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))) valid = false;
        if (!valid) code = '?';
        std::string text = valid ? value.substr(i, length) : "?";
        i += valid ? length : 1;
        if (code < 32 || (code >= 0x7f && code < 0xa0) || code == 0x2028 || code == 0x2029) { code = ' '; text = " "; }
        const bool combining = (code >= 0x300 && code <= 0x36f) || (code >= 0xfe00 && code <= 0xfe0f);
        const bool wide = code >= 0x1100 && (code <= 0x115f || code == 0x2329 || code == 0x232a ||
            (code >= 0x2e80 && code <= 0xa4cf) || (code >= 0xac00 && code <= 0xd7a3) ||
            (code >= 0xf900 && code <= 0xfaff) || (code >= 0xfe10 && code <= 0xfe6f) ||
            (code >= 0xff01 && code <= 0xff60) || (code >= 0xffe0 && code <= 0xffe6) || code >= 0x1f300);
        result.push_back({text, code, combining ? 0 : wide ? 2 : 1});
    }
    return result;
}
inline int cells(const std::string& value) {
    int count = 0;
    for (const auto& glyph : glyphs(value)) count += glyph.width;
    return count;
}
inline std::string clip(const std::string& value, int width) {
    std::string result;
    int count = 0;
    for (const auto& glyph : glyphs(value)) {
        if (count + glyph.width > width) break;
        result += glyph.text;
        count += glyph.width;
    }
    return result;
}
inline void popCharacter(std::string& value) {
    if (value.empty()) return;
    std::size_t last = value.size() - 1;
    while (last && (static_cast<unsigned char>(value[last]) & 0xc0) == 0x80) --last;
    value.erase(last);
}
struct Style {
    int fg, bg;
    bool bold;
    Style(int foreground = 252, int background = 234, bool strong = false) : fg(foreground), bg(background), bold(strong) {}
    bool operator==(const Style& other) const { return fg == other.fg && bg == other.bg && bold == other.bold; }
};
struct Cell { std::string text = " "; Style style; bool tail = false; };
class Screen {
    std::vector<Cell> buffer;
public:
    int width, height;
    Screen(int columns, int rows) : buffer(columns * rows), width(columns), height(rows) {}
    void fill(int x, int y, int length, Style style) {
        for (int i = 0; i < length; ++i) text(x + i, y, " ", style, 1);
    }
    void text(int x, int y, const std::string& value, Style style = Style(), int limit = 100000) {
        if (y < 0 || y >= height) return;
        const int end = std::min(width, x + std::max(0, limit));
        for (const auto& glyph : glyphs(value)) {
            if (!glyph.width) {
                int previous = x - 1;
                if (previous >= 0 && previous < width && buffer[y * width + previous].tail) --previous;
                if (previous >= 0 && previous < width) buffer[y * width + previous].text += glyph.text;
                continue;
            }
            if (x + glyph.width > end) break;
            if (x >= 0) {
                if (buffer[y * width + x].tail && x) buffer[y * width + x - 1] = Cell();
                if (x + 1 < width && buffer[y * width + x + 1].tail) buffer[y * width + x + 1] = Cell();
                Cell& cell = buffer[y * width + x];
                cell.text = glyph.text; cell.style = style; cell.tail = false;
                if (glyph.width == 2) {
                    Cell& tail = buffer[y * width + x + 1];
                    tail.text.clear(); tail.style = style; tail.tail = true;
                }
            }
            x += glyph.width;
        }
    }
    void box(int x, int y, int w, int h, const std::string& title) {
        if (w < 2 || h < 2) return;
        text(x, y, "+" + std::string(w - 2, '-') + "+", Style(240));
        text(x, y + h - 1, "+" + std::string(w - 2, '-') + "+", Style(240));
        for (int row = y + 1; row < y + h - 1; ++row) {
            text(x, row, "|", Style(240)); text(x + w - 1, row, "|", Style(240));
        }
        text(x + 2, y, " " + title + " ", Style(117, 234, true), w - 4);
    }
    std::string render(bool ansi) const {
        std::string result = ansi ? "\x1b[H" : "";
        Style previous(-1, -1);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const Cell& cell = buffer[y * width + x];
                if (cell.tail) continue;
                if (ansi && !(cell.style == previous)) {
                    result += "\x1b[0;38;5;" + std::to_string(cell.style.fg) + ";48;5;" + std::to_string(cell.style.bg) + (cell.style.bold ? ";1m" : "m");
                    previous = cell.style;
                }
                result += cell.text;
            }
            if (y + 1 < height) result += ansi ? "\r\n" : "\n";
        }
        return result + (ansi ? "\x1b[0m" : "\n");
    }
};

#ifndef _WIN32
inline volatile std::sig_atomic_t& resized() { static volatile std::sig_atomic_t value = 0; return value; }
inline void onResize(int) { resized() = 1; }
#endif
class Terminal {
#ifdef _WIN32
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE), output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD inputMode = 0, outputMode = 0;
    UINT outputCodePage = 0;
    wchar_t surrogate = 0;
#else
    termios original;
    struct sigaction originalSignal;
    std::string pending;
    bool byte(char& value, int milliseconds) {
        if (!pending.empty()) { value = pending.front(); pending.erase(0, 1); return true; }
        fd_set set;
        FD_ZERO(&set); FD_SET(STDIN_FILENO, &set);
        timeval timeout = {milliseconds / 1000, (milliseconds % 1000) * 1000};
        return select(STDIN_FILENO + 1, &set, nullptr, nullptr, &timeout) > 0 && ::read(STDIN_FILENO, &value, 1) == 1;
    }
#endif
public:
    Terminal() {
#ifdef _WIN32
        if (!GetConsoleMode(input, &inputMode) || !GetConsoleMode(output, &outputMode)) throw std::runtime_error("Run fan-tui in an interactive terminal.");
        if (!SetConsoleMode(output, outputMode | 0x0004)) throw std::runtime_error("This terminal does not support ANSI output.");
        if (!SetConsoleMode(input, (inputMode & ~(ENABLE_ECHO_INPUT | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT | ENABLE_QUICK_EDIT_MODE | 0x0200)) | ENABLE_EXTENDED_FLAGS | ENABLE_WINDOW_INPUT)) {
            SetConsoleMode(output, outputMode);
            throw std::runtime_error("Cannot enter interactive console mode.");
        }
        outputCodePage = GetConsoleOutputCP(); SetConsoleOutputCP(CP_UTF8);
#else
        if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO) || tcgetattr(STDIN_FILENO, &original)) throw std::runtime_error("Run fan-tui in an interactive terminal.");
        termios raw = original;
        raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
        raw.c_iflag &= ~(IXON | ICRNL | INLCR);
        raw.c_cc[VMIN] = 0; raw.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw)) throw std::runtime_error("Cannot enter terminal mode.");
        resized() = 0;
        struct sigaction action = {};
        action.sa_handler = onResize; sigemptyset(&action.sa_mask);
        sigaction(SIGWINCH, &action, &originalSignal);
#endif
        std::cout << "\x1b[?1049h\x1b[?25l\x1b[?7l\x1b[2J" << std::flush;
    }
    ~Terminal() {
        std::cout << "\x1b[0m\x1b[?7h\x1b[?25h\x1b[?1049l" << std::flush;
#ifdef _WIN32
        SetConsoleMode(input, inputMode); SetConsoleMode(output, outputMode); SetConsoleOutputCP(outputCodePage);
#else
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &original); sigaction(SIGWINCH, &originalSignal, nullptr);
#endif
    }
    std::pair<int, int> size() const {
        int width = 80, height = 24;
#ifdef _WIN32
        CONSOLE_SCREEN_BUFFER_INFO info;
        if (GetConsoleScreenBufferInfo(output, &info)) { width = info.srWindow.Right - info.srWindow.Left + 1; height = info.srWindow.Bottom - info.srWindow.Top + 1; }
#else
        winsize info = {};
        if (!ioctl(STDOUT_FILENO, TIOCGWINSZ, &info)) { width = info.ws_col; height = info.ws_row; }
#endif
        return {std::max(1, std::min(320, width)), std::max(1, std::min(120, height))};
    }
    Key read() {
#ifdef _WIN32
        if (WaitForSingleObject(input, 200) != WAIT_OBJECT_0) return {};
        INPUT_RECORD event;
        DWORD count;
        if (!ReadConsoleInputW(input, &event, 1, &count) || !count) return {};
        if (event.EventType == WINDOW_BUFFER_SIZE_EVENT) return {KeyKind::Resize};
        if (event.EventType != KEY_EVENT || !event.Event.KeyEvent.bKeyDown) return {};
        const KEY_EVENT_RECORD& key = event.Event.KeyEvent;
        if ((key.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) && (key.wVirtualKeyCode == 'C' || key.wVirtualKeyCode == 'D' || key.wVirtualKeyCode == 'Q')) return {KeyKind::Quit};
        if ((key.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) && key.wVirtualKeyCode == 'U') return {KeyKind::Clear};
        switch (key.wVirtualKeyCode) {
            case VK_UP: return {KeyKind::Up}; case VK_DOWN: return {KeyKind::Down};
            case VK_LEFT: return {KeyKind::Left}; case VK_RIGHT: return {KeyKind::Right};
            case VK_HOME: return {KeyKind::Home}; case VK_END: return {KeyKind::End};
            case VK_PRIOR: return {KeyKind::PageUp}; case VK_NEXT: return {KeyKind::PageDown};
            case VK_RETURN: return {KeyKind::Enter}; case VK_ESCAPE: return {KeyKind::Escape};
            case VK_BACK: return {KeyKind::Backspace}; case VK_TAB: return {KeyKind::Tab};
            case VK_F1: return {KeyKind::F1}; case VK_F2: return {KeyKind::F2}; case VK_F3: return {KeyKind::F3};
            case VK_F4: return {KeyKind::F4};
            case VK_F5: return {KeyKind::F5}; case VK_F6: return {KeyKind::F6};
        }
        const wchar_t ch = key.uChar.UnicodeChar;
        if (ch >= 0xd800 && ch <= 0xdbff) { surrogate = ch; return {}; }
        if (ch >= 0xdc00 && ch <= 0xdfff && surrogate) {
            const std::wstring text = {surrogate, ch}; surrogate = 0;
            return {KeyKind::Character, files::utf8(text)};
        }
        surrogate = 0;
        return ch >= 32 && ch != 127 ? Key(KeyKind::Character, files::utf8(std::wstring(1, ch))) : Key();
#else
        if (resized()) { resized() = 0; return {KeyKind::Resize}; }
        char ch;
        if (!byte(ch, 200)) return {};
        if (ch == 3 || ch == 4 || ch == 17) return {KeyKind::Quit};
        if (ch == 21) return {KeyKind::Clear};
        if (ch == '\r' || ch == '\n') return {KeyKind::Enter};
        if (ch == 127 || ch == 8) return {KeyKind::Backspace};
        if (ch == '\t') return {KeyKind::Tab};
        if (ch == 27) {
            std::string sequence;
            char next;
            if (!byte(next, 25)) return {KeyKind::Escape};
            if (next != '[' && next != 'O') {
                pending.insert(pending.begin(), next);
                return {KeyKind::Escape};
            }
            sequence += next;
            while (sequence.size() < 8 && byte(next, 25)) {
                sequence += next;
                if (sequence.size() > 1 && ((next >= 'A' && next <= 'Z') || next == '~')) break;
            }
            if (sequence == "[A") return {KeyKind::Up};
            if (sequence == "[B") return {KeyKind::Down};
            if (sequence == "[C") return {KeyKind::Right};
            if (sequence == "[D") return {KeyKind::Left};
            if (sequence == "[H" || sequence == "[1~") return {KeyKind::Home};
            if (sequence == "[F" || sequence == "[4~") return {KeyKind::End};
            if (sequence == "[5~") return {KeyKind::PageUp};
            if (sequence == "[6~") return {KeyKind::PageDown};
            if (sequence == "OP" || sequence == "[11~") return {KeyKind::F1};
            if (sequence == "OQ" || sequence == "[12~") return {KeyKind::F2};
            if (sequence == "OR" || sequence == "[13~") return {KeyKind::F3};
            if (sequence == "OS" || sequence == "[14~") return {KeyKind::F4};
            if (sequence == "[15~") return {KeyKind::F5};
            if (sequence == "[17~") return {KeyKind::F6};
            if (sequence == "[200~" || sequence == "[201~") return {};
            return {KeyKind::Escape};
        }
        std::string text(1, ch);
        const unsigned char first = static_cast<unsigned char>(ch);
        const int count = first >= 0xf0 ? 4 : first >= 0xe0 ? 3 : first >= 0xc0 ? 2 : 1;
        for (int i = 1; i < count; ++i) if (byte(ch, 25)) text += ch;
        return {KeyKind::Character, text};
#endif
    }
};
} }
#endif
