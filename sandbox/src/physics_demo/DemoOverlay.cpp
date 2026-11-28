#include "DemoOverlay.hpp"

#include <Windows.h>
#include <string>

namespace agi::physics_demo {

namespace {

constexpr wchar_t kClassName[] = L"AGIPhysicsDemoOverlay";
constexpr int kMargin = 10;

LRESULT CALLBACK overlayProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE; // clicks never steal focus from the render window
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, RGB(230, 236, 245));
            SetBkColor(dc, RGB(18, 22, 30));
            static HBRUSH brush = CreateSolidBrush(RGB(18, 22, 30));
            return reinterpret_cast<LRESULT>(brush);
        }
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

std::wstring widen(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    // STATIC controls need CRLF line breaks.
    std::wstring crlf;
    crlf.reserve(out.size() + 32u);
    for (const wchar_t c : out) {
        if (c == L'\n') crlf.push_back(L'\r');
        crlf.push_back(c);
    }
    return crlf;
}

} // namespace

DemoOverlay::~DemoOverlay() {
    destroy();
}

bool DemoOverlay::create(void* ownerHwnd, int width, int height) {
    m_owner = ownerHwnd;
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = overlayProc;
    wc.hInstance     = instance;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(18, 22, 30));
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc); // fails harmlessly if already registered

    HWND popup = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT, kClassName, L"AGI metrics",
                                 WS_POPUP, 0, 0, width, height, static_cast<HWND>(ownerHwnd), nullptr, instance, nullptr);
    if (popup == nullptr) {
        return false;
    }
    SetLayeredWindowAttributes(popup, 0, 225, LWA_ALPHA);
    HWND label = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT, 8, 6, width - 16, height - 12,
                                 popup, nullptr, instance, nullptr);
    HFONT font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    if (label != nullptr && font != nullptr) {
        SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }
    m_popup = popup;
    m_label = label;
    m_font  = font;
    ShowWindow(popup, SW_SHOWNOACTIVATE);
    return true;
}

void DemoOverlay::destroy() noexcept {
    if (m_popup != nullptr) {
        DestroyWindow(static_cast<HWND>(m_popup));
        m_popup = nullptr;
        m_label = nullptr;
    }
    if (m_font != nullptr) {
        DeleteObject(static_cast<HFONT>(m_font));
        m_font = nullptr;
    }
}

void DemoOverlay::resize(int width, int height) noexcept {
    if (m_popup == nullptr) {
        return;
    }
    SetWindowPos(static_cast<HWND>(m_popup), nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (m_label != nullptr) {
        SetWindowPos(static_cast<HWND>(m_label), nullptr, 8, 6, width - 16, height - 12, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void DemoOverlay::update(std::string_view utf8Text) {
    if (m_popup == nullptr) {
        return;
    }
    HWND owner = static_cast<HWND>(m_owner);
    POINT origin{kMargin, kMargin};
    ClientToScreen(owner, &origin);
    const bool minimized = IsIconic(owner) != FALSE;
    SetWindowPos(static_cast<HWND>(m_popup), nullptr, origin.x, origin.y, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | ((m_visible && !minimized) ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    if (m_visible && m_label != nullptr) {
        SetWindowTextW(static_cast<HWND>(m_label), widen(utf8Text).c_str());
    }
}

void DemoOverlay::setVisible(bool visible) noexcept {
    m_visible = visible;
    if (m_popup != nullptr) {
        ShowWindow(static_cast<HWND>(m_popup), visible ? SW_SHOWNOACTIVATE : SW_HIDE);
    }
}

} // namespace agi::physics_demo
