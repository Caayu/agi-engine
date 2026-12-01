#include "agi/platform/Window.hpp"
#include "agi/core/Log.hpp"

#include <Windows.h>
#include <windowsx.h>

namespace agi {

namespace {

constexpr const wchar_t* kWindowClassName = L"AGIEngineWin32WindowClass";

std::wstring utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring wide(static_cast<usize>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    return wide;
}

} // namespace

struct Window::Impl {
    HWND           hwnd{nullptr};
    HINSTANCE      hinstance{nullptr};
    InputSystem*   input{nullptr};
    ResizeCallback resizeCallback{};
    u32            width{1280};
    u32            height{720};
    bool           minimized{false};
    bool           shouldClose{false};
    bool           classRegistered{false};
    bool           cursorCaptured{false};
    bool           focused{true};
    bool           deviceInput{true}; // false: keys, buttons and mouse motion from the OS are not passed on

    // Pins the hidden cursor to the middle of the client area: clicks always
    // land on this window (never on an overlay or the title bar) and the
    // cursor reappears where the player expects it. Look uses raw motion.
    void clipCursorToClient() const {
        RECT rect{};
        if (hwnd != nullptr && GetClientRect(hwnd, &rect)) {
            POINT center{(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2};
            ClientToScreen(hwnd, &center);
            const RECT screen{center.x, center.y, center.x + 1, center.y + 1};
            ClipCursor(&screen);
        }
    }

    void setCaptured(bool captured) {
        if (captured == cursorCaptured) {
            return;
        }
        cursorCaptured = captured;
        if (captured) {
            clipCursorToClient();
            while (ShowCursor(FALSE) >= 0) {} // the display counter is shared: drive it below zero
        } else {
            ClipCursor(nullptr);
            while (ShowCursor(TRUE) < 0) {}
        }
        if (input != nullptr) {
            input->setRelativeMouse(captured);
        }
    }

    static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        Impl* self = nullptr;
        if (msg == WM_NCCREATE) {
            const auto* createStruct = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            self = static_cast<Impl*>(createStruct->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }

        if (msg == WM_GETMINMAXINFO) {
            // Asked before WM_NCCREATE too. The client area may be larger than
            // the desktop (a 4K capture on a smaller monitor): the default
            // limit would shrink the window without saying so.
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            if (info->ptMaxTrackSize.x < 16384) info->ptMaxTrackSize.x = 16384;
            if (info->ptMaxTrackSize.y < 16384) info->ptMaxTrackSize.y = 16384;
            return 0;
        }
        if (self != nullptr) {
            return self->handleMessage(hwnd, msg, wParam, lParam);
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    LRESULT handleMessage(HWND msgHwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        // A scripted run feeds the InputSystem itself: what somebody types or
        // moves meanwhile is not its input. Focus, size and close still are.
        if (!deviceInput && ((msg >= WM_KEYFIRST && msg <= WM_KEYLAST) || (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || msg == WM_INPUT)) {
            return DefWindowProcW(msgHwnd, msg, wParam, lParam);
        }
        switch (msg) {
            case WM_CLOSE:
                shouldClose = true;
                return 0;

            case WM_DESTROY:
                shouldClose = true;
                PostQuitMessage(0);
                return 0;

            case WM_KILLFOCUS:
                // Another window is in front: give the cursor back and
                // release every key so nothing stays held while away.
                focused = false;
                setCaptured(false);
                if (input != nullptr) {
                    input->resetAll();
                    input->onFocusChanged(false);
                }
                return 0;

            case WM_SETFOCUS:
                focused = true;
                if (input != nullptr) {
                    input->onFocusChanged(true);
                }
                return 0;

            case WM_INPUT:
                if (input != nullptr && cursorCaptured) {
                    RAWINPUT raw{};
                    UINT size = sizeof(raw);
                    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) != static_cast<UINT>(-1) &&
                        raw.header.dwType == RIM_TYPEMOUSE && (raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0) {
                        input->onRawMouseMoved(static_cast<f32>(raw.data.mouse.lLastX), static_cast<f32>(raw.data.mouse.lLastY));
                    }
                }
                break; // DefWindowProc releases the input handle

            case WM_MOVE:
                if (cursorCaptured) {
                    clipCursorToClient();
                }
                break;

            case WM_SIZE: {
                const u32 newWidth  = static_cast<u32>(LOWORD(lParam));
                const u32 newHeight = static_cast<u32>(HIWORD(lParam));
                minimized = (wParam == SIZE_MINIMIZED) || (newWidth == 0) || (newHeight == 0);
                if (!minimized && (newWidth != width || newHeight != height)) {
                    width  = newWidth;
                    height = newHeight;
                    if (resizeCallback) {
                        resizeCallback(width, height);
                    }
                }
                if (cursorCaptured) {
                    clipCursorToClient();
                }
                return 0;
            }

            case WM_KEYDOWN:
            case WM_SYSKEYDOWN:
                if (input != nullptr && wParam < InputSystem::kKeyCount) {
                    input->onKeyStateChanged(static_cast<u16>(wParam), true);
                }
                if (msg == WM_SYSKEYDOWN && wParam == VK_F4) {
                    return DefWindowProcW(msgHwnd, msg, wParam, lParam);
                }
                return 0;

            case WM_KEYUP:
            case WM_SYSKEYUP:
                if (input != nullptr && wParam < InputSystem::kKeyCount) {
                    input->onKeyStateChanged(static_cast<u16>(wParam), false);
                }
                return 0;

            case WM_LBUTTONDOWN:
                SetCapture(msgHwnd);
                if (input != nullptr) input->onMouseButtonChanged(MouseButton::Left, true);
                return 0;
            case WM_LBUTTONUP:
                ReleaseCapture();
                if (input != nullptr) input->onMouseButtonChanged(MouseButton::Left, false);
                return 0;

            case WM_RBUTTONDOWN:
                SetCapture(msgHwnd);
                if (input != nullptr) input->onMouseButtonChanged(MouseButton::Right, true);
                return 0;
            case WM_RBUTTONUP:
                ReleaseCapture();
                if (input != nullptr) input->onMouseButtonChanged(MouseButton::Right, false);
                return 0;

            case WM_MBUTTONDOWN:
                SetCapture(msgHwnd);
                if (input != nullptr) input->onMouseButtonChanged(MouseButton::Middle, true);
                return 0;
            case WM_MBUTTONUP:
                ReleaseCapture();
                if (input != nullptr) input->onMouseButtonChanged(MouseButton::Middle, false);
                return 0;

            case WM_MOUSEMOVE:
                if (input != nullptr) {
                    const auto mx = static_cast<f32>(GET_X_LPARAM(lParam));
                    const auto my = static_cast<f32>(GET_Y_LPARAM(lParam));
                    input->onMouseMoved(mx, my);
                }
                return 0;

            case WM_MOUSEWHEEL:
                if (input != nullptr) {
                    const f32 ticks = static_cast<f32>(GET_WHEEL_DELTA_WPARAM(wParam)) / static_cast<f32>(WHEEL_DELTA);
                    input->onMouseWheel(ticks);
                }
                return 0;

            default:
                break;
        }
        return DefWindowProcW(msgHwnd, msg, wParam, lParam);
    }
};

Window::Window()
    : m_impl(std::make_unique<Impl>()) {}

Window::~Window() {
    destroy();
}

bool Window::create(const WindowDesc& desc, InputSystem& input) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    m_impl->hinstance   = GetModuleHandleW(nullptr);
    m_impl->input       = &input;
    m_impl->width       = desc.width;
    m_impl->height      = desc.height;
    m_impl->shouldClose = false;

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.style         = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc   = &Impl::windowProc;
    wc.hInstance     = m_impl->hinstance;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon         = LoadIconW(nullptr, IDI_APPLICATION);
    // Dark until the first frame is presented (no white flash while the device starts).
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = kWindowClassName;

    if (RegisterClassExW(&wc) != 0) {
        m_impl->classRegistered = true;
    } else if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        AGI_LOG_ERROR("RegisterClassExW failed (Win32 error {}).", GetLastError());
        return false;
    }

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    if (desc.resizable) {
        style |= WS_THICKFRAME | WS_MAXIMIZEBOX;
    }

    RECT clientRect{0, 0, static_cast<LONG>(desc.width), static_cast<LONG>(desc.height)};
    AdjustWindowRectEx(&clientRect, style, FALSE, 0);

    const int windowWidth  = clientRect.right - clientRect.left;
    const int windowHeight = clientRect.bottom - clientRect.top;

    // Center window on primary monitor work area
    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    const int posX = workArea.left + ((workArea.right - workArea.left) - windowWidth) / 2;
    const int posY = workArea.top + ((workArea.bottom - workArea.top) - windowHeight) / 2;

    const std::wstring wideTitle = utf8ToWide(desc.title);
    m_impl->hwnd = CreateWindowExW(
        0,
        kWindowClassName,
        wideTitle.c_str(),
        style,
        posX,
        posY,
        windowWidth,
        windowHeight,
        nullptr,
        nullptr,
        m_impl->hinstance,
        m_impl.get()
    );

    if (m_impl->hwnd == nullptr) {
        AGI_LOG_ERROR("CreateWindowExW failed (Win32 error {}).", GetLastError());
        return false;
    }

    // Raw mouse motion for captured-cursor look (WM_INPUT). Without it the
    // window still works; look falls back to nothing while captured.
    RAWINPUTDEVICE mouse{};
    mouse.usUsagePage = 0x01; // generic desktop
    mouse.usUsage     = 0x02; // mouse
    mouse.hwndTarget  = m_impl->hwnd;
    if (!RegisterRawInputDevices(&mouse, 1, sizeof(mouse))) {
        AGI_LOG_WARN("RegisterRawInputDevices failed (Win32 error {}); captured mouse look is unavailable.", GetLastError());
    }

    ShowWindow(m_impl->hwnd, SW_SHOW);
    UpdateWindow(m_impl->hwnd);
    m_impl->focused = GetFocus() == m_impl->hwnd;
    input.onFocusChanged(m_impl->focused);
    return true;
}

void Window::setCursorCaptured(bool captured) {
    if (m_impl->hwnd == nullptr || (captured && !m_impl->focused)) {
        return; // never capture the cursor of a window that is not in front
    }
    m_impl->setCaptured(captured);
}

bool Window::setClientSize(u32 width, u32 height) {
    if (m_impl->hwnd == nullptr || width == 0u || height == 0u) {
        return false;
    }
    RECT rect{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    const auto style   = static_cast<DWORD>(GetWindowLongPtrW(m_impl->hwnd, GWL_STYLE));
    const auto exStyle = static_cast<DWORD>(GetWindowLongPtrW(m_impl->hwnd, GWL_EXSTYLE));
    if (!AdjustWindowRectEx(&rect, style, FALSE, exStyle)) {
        return false;
    }
    return SetWindowPos(m_impl->hwnd, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
}

bool Window::isCursorCaptured() const noexcept {
    return m_impl->cursorCaptured;
}

bool Window::hasFocus() const noexcept {
    return m_impl->focused;
}

void Window::destroy() {
    if (!m_impl) {
        return;
    }
    m_impl->setCaptured(false);
    if (m_impl->hwnd != nullptr) {
        DestroyWindow(m_impl->hwnd);
        m_impl->hwnd = nullptr;
    }
    if (m_impl->classRegistered) {
        UnregisterClassW(kWindowClassName, m_impl->hinstance);
        m_impl->classRegistered = false;
    }
}

bool Window::pollEvents() {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            m_impl->shouldClose = true;
            return false;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return !m_impl->shouldClose;
}

void Window::requestClose() {
    m_impl->shouldClose = true;
}

void Window::setTitle(std::string_view title) {
    if (m_impl->hwnd != nullptr) {
        const std::wstring wideTitle = utf8ToWide(title);
        SetWindowTextW(m_impl->hwnd, wideTitle.c_str());
    }
}

void Window::setDeviceInputEnabled(bool enabled) noexcept {
    m_impl->deviceInput = enabled;
}

void Window::setResizeCallback(ResizeCallback callback) {
    m_impl->resizeCallback = std::move(callback);
}

u32 Window::width() const noexcept {
    return m_impl->width;
}

u32 Window::height() const noexcept {
    return m_impl->height;
}

f32 Window::aspectRatio() const noexcept {
    return (m_impl->height > 0)
        ? (static_cast<f32>(m_impl->width) / static_cast<f32>(m_impl->height))
        : (16.0f / 9.0f);
}

bool Window::isMinimized() const noexcept {
    return m_impl->minimized;
}

bool Window::shouldClose() const noexcept {
    return m_impl->shouldClose;
}

void* Window::nativeHandle() const noexcept {
    return m_impl->hwnd;
}

} // namespace agi
