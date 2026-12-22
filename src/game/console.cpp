#include "game/console.h"

#include <cstdio>
#include <cstring>

#include "game/pending.h"
#ifdef HD2_DEDICATED
#include "net/rpc_game.h"
#endif

#include <csignal>
#include <string>
#if LS3D_POSIX
#include <cerrno>
#include <thread>
#include <unistd.h>
#endif

namespace {

const char INPUT_PROMPT[] = ">";                         // 0x0083686c

char *NewInputBuffer()
{
    char *buffer = new char[C_Console::INPUT_BUFFER_SIZE];
    std::strcpy(buffer, INPUT_PROMPT);
    return buffer;
}

// Set by the handlers below, read by the server's loop.
volatile std::sig_atomic_t s_quitRequested = 0;

#if LS3D_POSIX
// A line of standard input, its end of line dropped; false at the input's end. (Not fgets: it holds standard input's
// lock while it waits, and exit, flushing the streams, would wait for it: for the next line typed.)
bool ReadLine(char *line, size_t size)
{
    size_t length = 0;
    char ch;
    for (;;) {
        const ssize_t got = read(STDIN_FILENO, &ch, 1);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0) {
            line[length] = '\0';
            return length > 0;
        }
        if (ch == '\n')
            break;
        if (length + 1 < size)
            line[length++] = ch;
    }
    line[length] = '\0';
    return true;
}
#else
bool ReadLine(char *line, size_t size)
{
    return std::fgets(line, static_cast<int>(size), stdin) != nullptr;
}
#endif

#if LS3D_POSIX
void OnQuitSignal(int)
{
    s_quitRequested = 1;
}
#else
BOOL WINAPI OnConsoleControl(DWORD type)
{
    // (A logoff is someone else's: a server run as a service keeps running.)
    if (type == CTRL_LOGOFF_EVENT)
        return TRUE;
    s_quitRequested = 1;
    // The console's closing and the shutdown end the process once this returns: the loop is given the time it
    // takes to quit (main's return ends the process, and this thread with it).
    if (type == CTRL_CLOSE_EVENT || type == CTRL_SHUTDOWN_EVENT)
        Sleep(5000);
    return TRUE;
}

// Standard input, output and error as they were given: a pipe or a file (a service, a server manager) is used as
// it is. Those not given are a console's, a new one (this is a windowed program: none is open for it, and a
// terminal it was started from goes on reading its own input).
void OpenStandardStreams()
{
    const auto given = [](DWORD which) {
        const HANDLE handle = GetStdHandle(which);
        return handle && handle != INVALID_HANDLE_VALUE;
    };
    const bool in = given(STD_INPUT_HANDLE), out = given(STD_OUTPUT_HANDLE), err = given(STD_ERROR_HANDLE);
    if (in && out && err)
        return;
    if (!AllocConsole())
        return;
    if (!in)
        std::freopen("CONIN$", "r", stdin);
    if (!out)
        std::freopen("CONOUT$", "w", stdout);
    if (!err)
        std::freopen("CONOUT$", "w", stderr);
}
#endif

} // namespace

C_Console::C_Console()
{
    InitializeCriticalSection(&m_lock);
    m_input = NewInputBuffer();
}

C_Console::~C_Console()
{
    DeleteCriticalSection(&m_lock);
    delete[] m_input;
    for (char *line : m_history)
        delete[] line;
    for (char *command : m_commands)
        delete[] command;
    while (!m_widgets.empty()) {
        delete m_widgets.back();
        m_widgets.pop_back();
    }
}

bool C_Console::IsStdio()
{
#if LS3D_POSIX
    return true;
#elif defined(HD2_DEDICATED)
    // (The original's window with "-window". Looked for outside the management switches' values: rpc_game.h.)
    static const bool stdio = std::strstr(rpc::CommandLine(), "-window") == nullptr;
    return stdio;
#else
    return false;   // (the game's: its window)
#endif
}

bool C_Console::QuitRequested()
{
    return s_quitRequested != 0;
}

// Each line typed on standard input is a command, as one typed into the window and submitted with Enter (the
// prompt in front). The reader thread queues them under the lock, which PopCommand takes too. (At the input's end
// the thread ends: a server given no input runs on.)
void C_Console::ReadInput()
{
    char line[INPUT_BUFFER_SIZE];
    while (ReadLine(line, sizeof line)) {
        line[std::strcspn(line, "\r\n")] = '\0';
        std::string text = std::string(INPUT_PROMPT) + line;
        if (text.size() > MAX_INPUT_LENGTH + sizeof INPUT_PROMPT - 1)
            text.resize(MAX_INPUT_LENGTH + sizeof INPUT_PROMPT - 1);
        char *command = NewInputBuffer();
        std::strcpy(command, text.c_str());
        EnterCriticalSection(&m_lock);
        m_commands.push_front(command);
        LeaveCriticalSection(&m_lock);
    }
}

#if LS3D_POSIX
// Off Windows the console is the terminal: its lines go to standard output, the commands come from standard input.
void C_Console::Create()
{
#ifdef HD2_DEDICATED   // (the game's are SDL's: its window's close request)
    std::signal(SIGTERM, OnQuitSignal);
    std::signal(SIGINT, OnQuitSignal);
#endif
    std::thread([this] { ReadInput(); }).detach();
}
#else
DWORD WINAPI C_Console::ReadInputThread(void *console)
{
    static_cast<C_Console *>(console)->ReadInput();
    return 0;
}

void C_Console::Create()
{
    WNDCLASSEXA windowClass = {};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_VREDRAW | CS_HREDRAW | CS_DBLCLKS;
    windowClass.lpfnWndProc = ConsoleWindowProc;
    windowClass.hIcon = LoadIconA(nullptr, IDI_APPLICATION);
    windowClass.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    windowClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(LTGRAY_BRUSH));
    windowClass.lpszClassName = "WndConsole";
    windowClass.hIconSm = LoadIconA(nullptr, IDI_APPLICATION);
#ifdef HD2_DEDICATED   // the port's icon, when the exe has it (without hIconSm Windows takes the small one from it)
    if (HICON icon = LoadIconA(GetModuleHandleA(nullptr), MAKEINTRESOURCEA(1))) {
        windowClass.hIcon = icon;
        windowClass.hIconSm = nullptr;
    }
#endif
    RegisterClassExA(&windowClass);

    m_window = CreateWindowExA(0, "WndConsole", "Hidden & Dangerous II Console", 0x10EE000D,
                               0, 0, 480, 360, nullptr, nullptr, nullptr, nullptr);
    if (IsStdio()) {
        // The window is made but not shown: the voice server needs one, and a service manager's WM_CLOSE closes
        // the game as the window's close button does.
        OpenStandardStreams();
        // (Ctrl+C on: a process started in a group of its own, as cmd's "start" does, has it off.)
        SetConsoleCtrlHandler(nullptr, FALSE);
        SetConsoleCtrlHandler(OnConsoleControl, TRUE);
        if (HANDLE thread = CreateThread(nullptr, 0, ReadInputThread, this, 0, nullptr))
            CloseHandle(thread);
        return;
    }
    ShowWindow(m_window, SW_SHOW);

    // 10 point bold Courier.
    HDC dc = GetDC(m_window);
    const int height = MulDiv(10, GetDeviceCaps(dc, LOGPIXELSY), 72);
    m_font = CreateFontA(-height, 0, 0, 0, FW_BOLD, 0, 0, 0, 0, 0, 0, 0, 0, "Courier");
    ReleaseDC(m_window, dc);
}
#endif

char *C_Console::PopCommand()
{
    // (Locked: with standard input the reader thread queues the commands.)
    EnterCriticalSection(&m_lock);
    char *command = nullptr;
    if (!m_commands.empty()) {
        command = m_commands.back();
        m_commands.pop_back();
    }
    LeaveCriticalSection(&m_lock);
    return command;
}

void C_Console::OnChar(char ch)
{
    if (ch == '\b') {
        const size_t length = std::strlen(m_input);
        if (length > 0)
            m_input[length - 1] = '\0';
        RedrawInputLine();
    } else if (ch == '\r') {
        SubmitInputLine();
    } else if (std::strlen(m_input) < MAX_INPUT_LENGTH) {
        std::strncat(m_input, &ch, 1);
        RedrawInputLine();
    }
}

void C_Console::AddLine(const char *text)
{
    char *line = new char[std::strlen(text) + 1];
    std::strcpy(line, text);

    EnterCriticalSection(&m_lock);
    m_history.push_front(line);
    if (m_history.size() > MAX_HISTORY_LINES) {
        delete[] m_history.back();
        m_history.pop_back();
    }
#ifdef HD2_DEDICATED
    if (m_capture)
        m_capture->push_back(text);
#endif
    LeaveCriticalSection(&m_lock);
    if (IsStdio()) {
        std::printf("%s\n", text);
        std::fflush(stdout);
        return;
    }
#if !LS3D_POSIX
    InvalidateRect(m_window, nullptr, TRUE);
#endif
}

#ifdef HD2_DEDICATED
void C_Console::Capture(std::vector<std::string> *lines)
{
    EnterCriticalSection(&m_lock);
    m_capture = lines;
    LeaveCriticalSection(&m_lock);
}
#endif

void C_Console::MoveInputLineToHistory()
{
    EnterCriticalSection(&m_lock);
    m_history.push_front(m_input);
    if (m_history.size() > MAX_HISTORY_LINES) {
        delete[] m_history.back();
        m_history.pop_back();
    }
    LeaveCriticalSection(&m_lock);
    if (IsStdio()) {
        // (A map's loading progress: its dots, in one line.)
        std::printf("%s\n", m_input);
        std::fflush(stdout);
    }
    m_input = NewInputBuffer();
#if !LS3D_POSIX
    if (!IsStdio())
        InvalidateRect(m_window, nullptr, TRUE);
#endif
}

void C_Console::SubmitInputLine()
{
    // The queued command keeps the prompt character in front.
    m_commands.push_front(m_input);
    AddLine(m_input);
    m_input = NewInputBuffer();
}

RECT C_Console::InputLineRect(const RECT &client) const
{
    RECT rect = client;
    rect.top = rect.bottom * 2 - m_scrollPos - 17;
    return rect;
}

void C_Console::RedrawInputLine()
{
#if !LS3D_POSIX
    if (IsStdio())
        return;
    HDC dc = GetDC(m_window);
    SelectObject(dc, m_font);
    RECT rect = InputLineRect(m_client);

    // Pad with spaces so the previous, longer text is overwritten.
    char text[INPUT_BUFFER_SIZE];
    std::strcpy(text, m_input);
    const size_t length = std::strlen(text);
    std::memset(text + length, ' ', INPUT_BUFFER_SIZE - 1 - length);
    text[INPUT_BUFFER_SIZE - 1] = '\0';

    SetBkColor(dc, RGB(0xC0, 0xC0, 0xC0));
    DrawTextA(dc, text, -1, &rect, 0);
    for (C_ConsoleWidget *widget : m_widgets)
        widget->Draw(dc);
    ReleaseDC(m_window, dc);
#endif
}

#if !LS3D_POSIX
void C_Console::Paint(HDC dc, const RECT &client)
{
    m_client = client;
    SelectObject(dc, m_font);
    SetBkMode(dc, TRANSPARENT);

    RECT rect = InputLineRect(client);
    DrawTextA(dc, m_input, -1, &rect, 0);

    // History upwards from the input line, newest first, 12 pixels per line.
    rect.top -= 5;
    EnterCriticalSection(&m_lock);
    for (const char *line : m_history) {
        rect.top -= 12;
        DrawTextA(dc, line, -1, &rect, 0);
    }
    LeaveCriticalSection(&m_lock);
}

LRESULT CALLBACK ConsoleWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message) {
    case WM_CREATE:
        return 0;
    case WM_SIZE: {
        const int height = HIWORD(lParam);
        SetScrollRange(window, SB_VERT, 0, height, FALSE);
        GetConsole()->SetScrollPosition(height);
        SetScrollPos(window, SB_VERT, height, TRUE);
        return DefWindowProcA(window, WM_SIZE, wParam, lParam);
    }
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        GetClientRect(window, &paint.rcPaint);
        GetConsole()->Paint(dc, paint.rcPaint);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_CLOSE:
        // Closing the console quits the game.
        GetGameApp()->m_state->SetState(GAME_STATE_QUIT);
        return 0;
    case WM_CHAR:
        GetConsole()->OnChar(static_cast<char>(wParam));
        return 0;
    case WM_VSCROLL:
        if (LOWORD(wParam) == SB_THUMBPOSITION || LOWORD(wParam) == SB_THUMBTRACK) {
            const int pos = static_cast<short>(HIWORD(wParam));
            SetScrollPos(window, SB_VERT, pos, TRUE);
            GetConsole()->SetScrollPosition(pos);
            InvalidateRect(window, nullptr, TRUE);
        }
        return 0;
    default:
        return DefWindowProcA(window, message, wParam, lParam);
    }
}
#endif
