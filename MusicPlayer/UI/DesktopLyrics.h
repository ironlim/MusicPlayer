#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>
#include "../Core/AppConstants.h"
#include "../Core/ConfigManager.h"
#include "../Utils/CommonUtils.h"

namespace Audio {
    class DesktopLyrics {
    public:
        static DesktopLyrics& Instance() {
            static DesktopLyrics inst;
            return inst;
        }

        bool Initialize(HINSTANCE hInstance) {
            if (m_hwnd) return true;

            WNDCLASSEXW wc = { sizeof(wc) };
            wc.lpfnWndProc = WndProc;
            wc.hInstance = hInstance;
            wc.lpszClassName = Constants::LYRICS_WINDOW_CLASS;
            wc.hCursor = LoadCursor(nullptr, IDC_HAND);
            RegisterClassExW(&wc);

            int screenW = GetSystemMetrics(SM_CXSCREEN);
            int screenH = GetSystemMetrics(SM_CYSCREEN);
            m_width = Constants::LYRICS_WINDOW_WIDTH;
            m_height = Constants::LYRICS_WINDOW_HEIGHT;
            m_baseX = (screenW - m_width) / 2;
            m_baseY = screenH - m_height - 85;

            DWORD exFlags = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
            if (m_clickThrough) exFlags |= WS_EX_TRANSPARENT;

            m_hwnd = CreateWindowExW(
                exFlags, wc.lpszClassName, L"Desktop Lyrics",
                WS_POPUP, m_baseX, m_baseY, m_width, m_height,
                nullptr, nullptr, hInstance, nullptr
            );

            if (!m_hwnd) return false;

            HDC hdcScreen = GetDC(nullptr);
            m_hdcMem = CreateCompatibleDC(hdcScreen);
            m_hdcMask = CreateCompatibleDC(hdcScreen);

            BITMAPINFO bi = { 0 };
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = m_width;
            bi.bmiHeader.biHeight = -m_height;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;

            m_hBmp = CreateDIBSection(m_hdcMem, &bi, DIB_RGB_COLORS, &m_pvBits, nullptr, 0);
            m_hMaskBmp = CreateDIBSection(m_hdcMask, &bi, DIB_RGB_COLORS, &m_pvMaskBits, nullptr, 0);

            SelectObject(m_hdcMem, m_hBmp);
            SelectObject(m_hdcMask, m_hMaskBmp);
            SetBkMode(m_hdcMask, TRANSPARENT);
            ReleaseDC(nullptr, hdcScreen);

            UpdateFontsAndBackground();  
            ApplyWindowStyles();

            m_lastAnimTick = GetTickCount64();
            SetTimer(m_hwnd, 1, 33, nullptr);
            return true;
        }

        void SetVisible(bool visible) {
            if (!m_hwnd) return;
            if (visible) {
                if (m_animState == AnimState::Hidden || m_animState == AnimState::Disappearing) {
                    m_animState = AnimState::Appearing;
                    m_lastAnimTick = GetTickCount64();
                    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
                    SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                }
            }
            else {
                if (m_animState == AnimState::Visible || m_animState == AnimState::Appearing) {
                    m_animState = AnimState::Disappearing;
                    m_lastAnimTick = GetTickCount64();
                }
            }
        }

        bool IsVisible() const { return m_animState != AnimState::Hidden; }

        void SetVisualConfig(float bgAlpha, int fontSize, int colorTheme, bool showNext, bool clickThrough) {
            bool changedStyle = (m_clickThrough != clickThrough);
            bool changedRender = (m_bgAlpha != bgAlpha || m_fontSize != fontSize);

            m_bgAlpha = (std::clamp)(bgAlpha, 0.0f, 1.0f);
            m_fontSize = (std::clamp)(fontSize, 20, 36);
            m_colorTheme = (std::clamp)(colorTheme, 0, 4);
            m_showNext = showNext;
            m_clickThrough = clickThrough;

            if (changedStyle) ApplyWindowStyles();
            if (changedRender) UpdateFontsAndBackground();  
            if (m_animState != AnimState::Hidden) Redraw();
        }

        void UpdateText(const std::string& currentLine, const std::string& nextLine) {
            if (m_currentLine == currentLine && m_nextLine == nextLine) return;

            m_prevLine1 = m_currentLine;
            m_prevLine2 = m_nextLine;
            m_currentLine = currentLine;
            m_nextLine = nextLine;
            m_lyricAnimProgress = 0.0f;

            if (m_animState != AnimState::Hidden) Redraw();
        }

        void UpdateFillRatio(float ratio) {
            m_fillRatio = ratio;
        }

        void Shutdown() {
            if (m_hwnd) {
                KillTimer(m_hwnd, 1);
                DestroyWindow(m_hwnd);
                m_hwnd = nullptr;
            }
            if (m_hFontMain) { DeleteObject(m_hFontMain); m_hFontMain = nullptr; }
            if (m_hFontSub) { DeleteObject(m_hFontSub); m_hFontSub = nullptr; }
            if (m_hdcMem) { DeleteDC(m_hdcMem); m_hdcMem = nullptr; }
            if (m_hdcMask) { DeleteDC(m_hdcMask); m_hdcMask = nullptr; }
            if (m_hBmp) { DeleteObject(m_hBmp); m_hBmp = nullptr; }
            if (m_hMaskBmp) { DeleteObject(m_hMaskBmp); m_hMaskBmp = nullptr; }

            std::string fontDir = ConfigManager::GetAppDataDirectory() + "\\assets\\fonts";
            std::wstring fontPath = CommonUtils::Utf8ToWide(fontDir) + L"\\" + Constants::CUSTOM_LYRICS_FONT_FILE;
            RemoveFontResourceExW(fontPath.c_str(), FR_PRIVATE, 0);
        }

    private:
        DesktopLyrics() = default;
        ~DesktopLyrics() { Shutdown(); }

        void ApplyWindowStyles() {
            if (!m_hwnd) return;
            LONG exStyle = GetWindowLongW(m_hwnd, GWL_EXSTYLE);
            if (m_clickThrough) exStyle |= WS_EX_TRANSPARENT;
            else exStyle &= ~WS_EX_TRANSPARENT;
            SetWindowLongW(m_hwnd, GWL_EXSTYLE, exStyle);
        }

        void UpdateFontsAndBackground() {
            m_bgCache.assign(m_width * m_height, 0);
            uint8_t baseAlpha = static_cast<uint8_t>(m_bgAlpha * 220.0f);
            if (baseAlpha > 0) {
                for (int y = 0; y < m_height; ++y) {
                    for (int x = 0; x < m_width; ++x) {
                        float dx = 0.0f, dy = 0.0f, cornerRadius = 14.0f;
                        if (x < cornerRadius) dx = cornerRadius - x;
                        else if (x > m_width - cornerRadius) dx = x - (m_width - cornerRadius);
                        if (y < cornerRadius) dy = cornerRadius - y;
                        else if (y > m_height - cornerRadius) dy = y - (m_height - cornerRadius);

                        float dist = std::sqrt(dx * dx + dy * dy);
                        float aMult = (dist > cornerRadius - 1.0f) ? (std::max)(0.0f, cornerRadius - dist) : 1.0f;

                        if (aMult > 0.0f) {
                            uint8_t finalAlpha = static_cast<uint8_t>(baseAlpha * aMult);
                            uint8_t bgR = static_cast<uint8_t>(18 * finalAlpha / 255);
                            uint8_t bgG = static_cast<uint8_t>(20 * finalAlpha / 255);
                            uint8_t bgB = static_cast<uint8_t>(26 * finalAlpha / 255);
                            m_bgCache[y * m_width + x] = (finalAlpha << 24) | (bgR << 16) | (bgG << 8) | bgB;
                        }
                    }
                }
            }

            if (m_hFontMain) { DeleteObject(m_hFontMain); m_hFontMain = nullptr; }
            if (m_hFontSub) { DeleteObject(m_hFontSub); m_hFontSub = nullptr; }

            std::string fontDir = ConfigManager::GetAppDataDirectory() + "\\assets\\fonts";
            std::filesystem::create_directories(CommonUtils::Utf8ToWide(fontDir));
            std::wstring fontPath = CommonUtils::Utf8ToWide(fontDir) + L"\\" + Constants::CUSTOM_LYRICS_FONT_FILE;

            NONCLIENTMETRICSW ncm = { sizeof(NONCLIENTMETRICSW) };
            SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(NONCLIENTMETRICSW), &ncm, 0);
            std::wstring faceName = ncm.lfMessageFont.lfFaceName;

            if (std::filesystem::exists(fontPath)) {
                AddFontResourceExW(fontPath.c_str(), FR_PRIVATE, 0);
                faceName = Constants::CUSTOM_LYRICS_FONT_NAME;
            }

            m_hFontMain = CreateFontW(
                m_fontSize, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                faceName.c_str()
            );

            m_hFontSub = CreateFontW(
                m_fontSize - 8, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                faceName.c_str()
            );
        }

        static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
            switch (msg) {
            case WM_TIMER:
                if (wParam == 1) {
                    bool needsRedraw = false;
                    ULONGLONG now = GetTickCount64();
                    float dt = (now - Instance().m_lastAnimTick) / 1000.0f;
                    Instance().m_lastAnimTick = now;

                    if (Instance().m_animState == AnimState::Appearing) {
                        Instance().m_animProgress += dt * 4.0f;
                        if (Instance().m_animProgress >= 1.0f) {
                            Instance().m_animProgress = 1.0f;
                            Instance().m_animState = AnimState::Visible;
                        }
                        needsRedraw = true;
                    }
                    else if (Instance().m_animState == AnimState::Disappearing) {
                        Instance().m_animProgress -= dt * 4.0f;
                        if (Instance().m_animProgress <= 0.0f) {
                            Instance().m_animProgress = 0.0f;
                            Instance().m_animState = AnimState::Hidden;
                            ShowWindow(hwnd, SW_HIDE);
                        }
                        needsRedraw = true;
                    }

                    if (Instance().m_lyricAnimProgress < 1.0f) {
                        Instance().m_lyricAnimProgress += dt * 3.5f;
                        if (Instance().m_lyricAnimProgress > 1.0f) {
                            Instance().m_lyricAnimProgress = 1.0f;
                        }
                        needsRedraw = true;
                    }

                    if (std::abs(Instance().m_fillRatio - Instance().m_lastRenderedFillRatio) > 0.008f) {
                        needsRedraw = true;
                        Instance().m_lastRenderedFillRatio = Instance().m_fillRatio;
                    }

                    if (Instance().m_animState != AnimState::Hidden) {
                        if (++Instance().m_topmostTickCounter >= 60) {
                            Instance().m_topmostTickCounter = 0;
                            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                        }
                        if (needsRedraw || (Instance().m_animState == AnimState::Visible && Instance().m_isScrolling)) {
                            Instance().Redraw();
                        }
                    }
                }
                return 0;

            case WM_LBUTTONDOWN:
                if (!Instance().m_clickThrough) {
                    ReleaseCapture();
                    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                    return 0;
                }
                break;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }

        void Redraw() {
            if (!m_hwnd || !m_pvBits || !m_pvMaskBits || m_bgCache.empty()) return;
            int w = m_width, h = m_height;

            memcpy(m_pvBits, m_bgCache.data(), w * h * sizeof(uint32_t));

            auto Utf8ToW = [](const std::string& str) -> std::wstring {
                if (str.empty()) return L"";
                int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
                std::wstring wstr(size, 0);
                MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &wstr[0], size);
                if (!wstr.empty() && wstr.back() == L'\0') wstr.pop_back();
                return wstr;
                };

            std::wstring wLine1 = Utf8ToW(m_currentLine.empty() ? "Ironlim Music Player" : m_currentLine);
            std::wstring wLine2 = m_showNext ? Utf8ToW(m_nextLine) : L"";
            std::wstring wOldLine1 = Utf8ToW(m_prevLine1);
            std::wstring wOldLine2 = m_showNext ? Utf8ToW(m_prevLine2) : L"";

            SelectObject(m_hdcMask, m_hFontMain);
            SIZE size1 = { 0 }; GetTextExtentPoint32W(m_hdcMask, wLine1.c_str(), static_cast<int>(wLine1.length()), &size1);
            SIZE size2 = { 0 };
            if (m_showNext && !wLine2.empty()) {
                SelectObject(m_hdcMask, m_hFontSub);
                GetTextExtentPoint32W(m_hdcMask, wLine2.c_str(), static_cast<int>(wLine2.length()), &size2);
            }

            int maxW = w - 40;
            m_isScrolling = (size1.cx > maxW) || (size2.cx > maxW);

            auto CalcOffset = [&](int textWidth) -> int {
                int maxScroll = textWidth - maxW;
                if (maxScroll <= 0) return 0;
                int scrollDurMs = static_cast<int>((maxScroll / 50.0f) * 1000.0f);
                if (scrollDurMs < 2000) scrollDurMs = 2000;
                int pauseMs = 1500;
                int totalPeriod = scrollDurMs * 2 + pauseMs * 2;
                int t = GetTickCount64() % totalPeriod;
                if (t < pauseMs) return 0;
                t -= pauseMs;
                if (t < scrollDurMs) return (maxScroll * t) / scrollDurMs;
                t -= scrollDurMs;
                if (t < pauseMs) return maxScroll;
                t -= pauseMs;
                return maxScroll - (maxScroll * t) / scrollDurMs;
                };

            int off1 = CalcOffset(size1.cx);
            int off2 = CalcOffset(size2.cx);

            COLORREF mainColor = RGB(0, 240, 255);
            COLORREF unfilledColor = RGB(160, 180, 200);
            COLORREF subColor = RGB(160, 220, 255);
            if (m_colorTheme == 1) { mainColor = RGB(255, 200, 50); unfilledColor = RGB(200, 190, 170); subColor = RGB(255, 230, 150); }
            else if (m_colorTheme == 2) { mainColor = RGB(255, 60, 180); unfilledColor = RGB(200, 170, 190); subColor = RGB(255, 170, 210); }
            else if (m_colorTheme == 3) { mainColor = RGB(0, 255, 120); unfilledColor = RGB(160, 200, 180); subColor = RGB(150, 255, 200); }
            else if (m_colorTheme == 4) { mainColor = RGB(255, 255, 255); unfilledColor = RGB(150, 160, 170); subColor = RGB(190, 200, 210); }

            auto DrawBlendedText = [&](HFONT hFont, int fontH, const std::wstring& text, int startX, int startY, int textWidth, COLORREF color, COLORREF fillColor, float fillRatio, int shadowOffset, uint8_t alphaMult) {
                if (alphaMult == 0 || text.empty()) return;

                int minY = (std::max)(0, startY + shadowOffset - 2);
                int maxY = (std::min)(h, startY + shadowOffset + fontH + 10);
                if (minY >= maxY) return;

                int minX = (std::max)(20, startX + shadowOffset - 4);
                int maxX = (textWidth > 0) ? (std::min)(w - 20, startX + shadowOffset + textWidth + 6) : (w - 20);
                if (minX >= maxX) return;

                uint32_t* srcMask = static_cast<uint32_t*>(m_pvMaskBits);
                memset(srcMask + minY * w, 0, static_cast<size_t>(maxY - minY) * static_cast<size_t>(w) * sizeof(uint32_t));

                SelectObject(m_hdcMask, hFont);
                SetTextColor(m_hdcMask, RGB(255, 255, 255));
                RECT drawRc = { startX + shadowOffset, startY + shadowOffset, startX + shadowOffset + 4000, startY + shadowOffset + fontH + 12 };
                DrawTextW(m_hdcMask, text.c_str(), -1, &drawRc, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);

                uint32_t* dst = static_cast<uint32_t*>(m_pvBits);

                uint32_t ur = GetRValue(color), ug = GetGValue(color), ub = GetBValue(color);
                uint32_t fr = GetRValue(fillColor), fg = GetGValue(fillColor), fb = GetBValue(fillColor);

                int fillLimitX = startX + shadowOffset + static_cast<int>(textWidth * fillRatio);

                for (int y = minY; y < maxY; ++y) {
                    uint32_t rowBase = static_cast<uint32_t>(y * w);
                    for (int x = minX; x < maxX; ++x) {
                        uint32_t idx = rowBase + static_cast<uint32_t>(x);
                        uint32_t maskVal = srcMask[idx] & 0xFF;
                        if (maskVal > 0) {
                            float edgeFade = 1.0f;
                            if (x < 35) edgeFade = (x - 20) / 15.0f;
                            else if (x > w - 35) edgeFade = (w - 20 - x) / 15.0f;

                            uint32_t textAlpha = static_cast<uint32_t>((maskVal * alphaMult * edgeFade) / 255.0f);
                            if (textAlpha == 0) continue;

                            uint32_t tr = (x <= fillLimitX) ? fr : ur;
                            uint32_t tg = (x <= fillLimitX) ? fg : ug;
                            uint32_t tb = (x <= fillLimitX) ? fb : ub;

                            uint32_t dstPx = dst[idx];
                            uint32_t dstA = (dstPx >> 24) & 0xFF, dstR = (dstPx >> 16) & 0xFF, dstG = (dstPx >> 8) & 0xFF, dstB = dstPx & 0xFF;

                            uint32_t invAlpha = 255 - textAlpha;
                            uint32_t outA = textAlpha + (dstA * invAlpha) / 255;
                            uint32_t outR = (tr * textAlpha + dstR * invAlpha) / 255;
                            uint32_t outG = (tg * textAlpha + dstG * invAlpha) / 255;
                            uint32_t outB = (tb * textAlpha + dstB * invAlpha) / 255;
                            dst[idx] = (outA << 24) | (outR << 16) | (outG << 8) | outB;
                        }
                    }
                }
                };

            float easeL = 1.0f - std::pow(1.0f - m_lyricAnimProgress, 3.0f);

            uint8_t oldAlpha = static_cast<uint8_t>(255 * (1.0f - easeL));
            uint8_t newAlpha = static_cast<uint8_t>(255 * easeL);

            int topMargin1 = m_showNext ? (h / 2 - m_fontSize) : (h / 2 - m_fontSize / 2);
            int topMargin2 = (std::max)(4, topMargin1) + m_fontSize + 4;

            int oldYOffset = static_cast<int>(-25.0f * easeL);
            int newYOffset = static_cast<int>(25.0f * (1.0f - easeL));

            int startX1 = (size1.cx <= maxW) ? (20 + (maxW - size1.cx) / 2) : (20 - off1);
            int startX2 = (size2.cx <= maxW) ? (20 + (maxW - size2.cx) / 2) : (20 - off2);

            int subFontSize = (std::max)(12, m_fontSize - 8);
            if (m_lyricAnimProgress < 1.0f) {
                SelectObject(m_hdcMask, m_hFontMain);
                SIZE sizeOld1 = { 0 }; GetTextExtentPoint32W(m_hdcMask, wOldLine1.c_str(), static_cast<int>(wOldLine1.length()), &sizeOld1);
                int startXOld1 = (sizeOld1.cx <= maxW) ? (20 + (maxW - sizeOld1.cx) / 2) : 20;

                DrawBlendedText(m_hFontMain, m_fontSize, wOldLine1, startXOld1, (std::max)(4, topMargin1) + oldYOffset, sizeOld1.cx, RGB(0, 0, 0), RGB(0, 0, 0), 0.0f, 2, static_cast<uint8_t>(oldAlpha * 0.5f));
                DrawBlendedText(m_hFontMain, m_fontSize, wOldLine1, startXOld1, (std::max)(4, topMargin1) + oldYOffset, sizeOld1.cx, mainColor, mainColor, 0.0f, 0, oldAlpha);
                if (m_showNext && !wOldLine2.empty()) {
                    SelectObject(m_hdcMask, m_hFontSub);
                    SIZE sizeOld2 = { 0 }; GetTextExtentPoint32W(m_hdcMask, wOldLine2.c_str(), static_cast<int>(wOldLine2.length()), &sizeOld2);
                    int startXOld2 = (sizeOld2.cx <= maxW) ? (20 + (maxW - sizeOld2.cx) / 2) : 20;
                    DrawBlendedText(m_hFontSub, subFontSize, wOldLine2, startXOld2, topMargin2 + oldYOffset, sizeOld2.cx, RGB(0, 0, 0), RGB(0, 0, 0), 0.0f, 1, static_cast<uint8_t>(oldAlpha * 0.4f));
                    DrawBlendedText(m_hFontSub, subFontSize, wOldLine2, startXOld2, topMargin2 + oldYOffset, sizeOld2.cx, subColor, subColor, 0.0f, 0, oldAlpha);
                }
            }

            DrawBlendedText(m_hFontMain, m_fontSize, wLine1, startX1, (std::max)(4, topMargin1) + newYOffset, size1.cx, RGB(0, 0, 0), RGB(0, 0, 0), 1.0f, 2, static_cast<uint8_t>(newAlpha * 0.55f));
            DrawBlendedText(m_hFontMain, m_fontSize, wLine1, startX1, (std::max)(4, topMargin1) + newYOffset, size1.cx, unfilledColor, mainColor, m_fillRatio, 0, newAlpha);

            if (m_showNext && !wLine2.empty()) {
                DrawBlendedText(m_hFontSub, subFontSize, wLine2, startX2, topMargin2 + newYOffset, size2.cx, RGB(0, 0, 0), RGB(0, 0, 0), 0.0f, 1, static_cast<uint8_t>(newAlpha * 0.4f));
                DrawBlendedText(m_hFontSub, subFontSize, wLine2, startX2, topMargin2 + newYOffset, size2.cx, subColor, subColor, 0.0f, 0, newAlpha);
            }

            float easeP = 1.0f - (1.0f - m_animProgress) * (1.0f - m_animProgress);
            int currentX = m_baseX;
            int currentY = m_baseY;

            if (m_animState == AnimState::Visible) {
                RECT rc;
                if (GetWindowRect(m_hwnd, &rc)) {
                    currentX = rc.left;
                    currentY = rc.top;
                    m_baseX = currentX;
                    m_baseY = currentY;
                }
            }
            else if (m_animState == AnimState::Appearing) {
                currentY = m_baseY + static_cast<int>((1.0f - easeP) * 20.0f);
            }
            else if (m_animState == AnimState::Disappearing) {
                currentY = m_baseY - static_cast<int>((1.0f - easeP) * 20.0f);
            }

            POINT ptSrc = { 0, 0 };
            SIZE sizeWnd = { w, h };
            POINT ptDst = { currentX, currentY };
            BYTE globalAlpha = static_cast<BYTE>(255.0f * easeP);
            BLENDFUNCTION blend = { AC_SRC_OVER, 0, globalAlpha, AC_SRC_ALPHA };

            HDC hdcScreen = GetDC(nullptr);
            UpdateLayeredWindow(m_hwnd, hdcScreen, &ptDst, &sizeWnd, m_hdcMem, &ptSrc, 0, &blend, ULW_ALPHA);
            ReleaseDC(nullptr, hdcScreen);
        }

    private:
        HWND m_hwnd{ nullptr };
        bool m_clickThrough{ false };
        bool m_isScrolling{ false };

        float m_bgAlpha{ 0.75f };
        int m_fontSize{ 26 };
        int m_colorTheme{ 0 };
        bool m_showNext{ true };

        std::string m_currentLine;
        std::string m_nextLine;
        std::string m_prevLine1;
        std::string m_prevLine2;

        enum class AnimState { Hidden, Appearing, Visible, Disappearing };
        AnimState m_animState{ AnimState::Hidden };
        float m_animProgress{ 0.0f };
        float m_lyricAnimProgress{ 1.0f };
        float m_fillRatio{ 0.0f };               
        float m_lastRenderedFillRatio{ -1.0f };  
        ULONGLONG m_lastAnimTick{ 0 };
        int m_topmostTickCounter{ 0 };

        int m_baseX{ 0 }, m_baseY{ 0 };
        int m_width{ 880 }, m_height{ 78 };

        HDC m_hdcMem{ nullptr }, m_hdcMask{ nullptr };
        HBITMAP m_hBmp{ nullptr }, m_hMaskBmp{ nullptr };
        void* m_pvBits{ nullptr };
        void* m_pvMaskBits{ nullptr };
        HFONT m_hFontMain{ nullptr }, m_hFontSub{ nullptr };
        std::vector<uint32_t> m_bgCache;
    };

}