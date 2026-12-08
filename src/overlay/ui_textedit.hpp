
// ================================================================================
// Monospace multiline editor bound straight to a host buffer.
// No copies, no std::string churn: every mutation writes through to `tx.buf`.
// ================================================================================

#pragma once
#include "ui_renderer.hpp"
#include "ui_state.hpp"
#include <cstring>

namespace melora::ui {

namespace ed {

inline int u8Prev(const char* b, int p) {
    if (p <= 0) return 0;
    --p;
    while (p > 0 && ((unsigned char)b[p] & 0xC0) == 0x80) --p;
    return p;
}

inline int u8Next(const char* b, int p, int len) {
    if (p >= len) return len;
    ++p;
    while (p < len && ((unsigned char)b[p] & 0xC0) == 0x80) ++p;
    return p;
}

inline int lineStart(const char* b, int p) {
    while (p > 0 && b[p - 1] != '\n') --p;
    return p;
}

inline int lineEnd(const char* b, int p, int len) {
    while (p < len && b[p] != '\n') ++p;
    return p;
}

inline int lineIndex(const char* b, int p) {
    int n = 0;
    for (int i = 0; i < p; ++i) if (b[i] == '\n') ++n;
    return n;
}

inline int lineCount(const char* b, int len) {
    int n = 1;
    for (int i = 0; i < len; ++i) if (b[i] == '\n') ++n;
    return n;
}

// Byte offset of (line, col) clamped to the real text.
inline int posFromLineCol(const char* b, int len, int line, int col) {
    int p = 0;
    while (line > 0 && p < len) {
        if (b[p] == '\n') { --line; ++p; continue; }
        ++p;
    }
    int e = lineEnd(b, p, len);
    return std::min(p + std::max(0, col), e);
}

inline std::string utf8FromWide(const std::wstring& ws) {
    if (ws.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), (int)ws.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), (int)ws.size(), &s[0], n, nullptr, nullptr);
    return s;
}

inline std::wstring wideFromUtf8(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

inline void replaceRange(TextEditState& tx, int a, int b, const std::string& ins) {
    if (!tx.buf || tx.cap == 0) return;
    int len = (int)std::strlen(tx.buf);
    a = std::clamp(a, 0, len);
    b = std::clamp(b, 0, len);
    if (a > b) std::swap(a, b);
    size_t cap = tx.cap;
    size_t next = (size_t)len - (size_t)(b - a) + ins.size();
    if (next + 1 > cap) return; // refuse instead of truncating mid-UTF-8
    std::memmove(tx.buf + a + ins.size(), tx.buf + b, (size_t)(len - b) + 1);
    if (!ins.empty()) std::memcpy(tx.buf + a, ins.data(), ins.size());
    tx.caret = a + (int)ins.size();
    tx.sel = tx.caret;
}

inline void eraseRange(TextEditState& tx) {
    int a = std::min(tx.caret, tx.sel), b = std::max(tx.caret, tx.sel);
    if (a == b) return;
    replaceRange(tx, a, b, {});
    tx.caret = tx.sel = a;
}

inline void copySelection(const TextEditState& tx) {
    int a = std::min(tx.caret, tx.sel), b = std::max(tx.caret, tx.sel);
    if (a == b || !tx.buf) return;
    std::string sub(tx.buf + a, (size_t)(b - a));
    std::wstring w = wideFromUtf8(sub);
    if (w.empty() || !OpenClipboard(nullptr)) return;
    EmptyClipboard();
    size_t bytes = (w.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem) {
        void* dst = GlobalLock(mem);
        if (dst) {
            std::memcpy(dst, w.c_str(), bytes);
            GlobalUnlock(mem);
            SetClipboardData(CF_UNICODETEXT, mem);
        } else {
            GlobalFree(mem);
        }
    }
    CloseClipboard();
}

inline std::string pasteText() {
    std::string out;
    if (!OpenClipboard(nullptr)) return out;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t* src = (const wchar_t*)GlobalLock(h);
        if (src) {
            out = utf8FromWide(src);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

} // namespace ed

// Draws the editor and consumes input while focused. Returns true when the
// wheel was used here so the caller skips its page scroll.
inline bool textEditor(Renderer& r, TextEditState& tx, const InputState& in, const Rect& box,
                       const std::string& placeholder, const MeloraTheme& th) {
    const float padX = 12.f, padY = 9.f;
    const float lineH = 18.f;
    const float cw = r.measureW("M", Font::Mono13);
    const float contentW = std::max(1.f, box.w - padX * 2.f);
    const float contentH = std::max(1.f, box.h - padY * 2.f);

    if (!tx.buf) {
        r.fillRoundedRect(box, 10.f, Color::FromRGB(18, 14, 24, 210));
        r.drawText(placeholder, Rect{ box.x + padX, box.y, box.w - padX * 2.f, box.h },
                   th.textMuted, Font::Mono13);
        return false;
    }

    int len = (int)std::strlen(tx.buf);
    tx.caret = std::clamp(tx.caret, 0, len);
    tx.sel = std::clamp(tx.sel, 0, len);

    const Rect inner{ box.x + padX, box.y + padY, contentW, contentH };
    float& sx = tx.scrollX;
    float& sy = tx.scroll;

    tx.blink += in.dt;

    auto caretPx = [&](int pos, float& outX, float& outY) {
        int line = ed::lineIndex(tx.buf, pos);
        int ls = ed::lineStart(tx.buf, pos);
        outX = (pos - ls) * cw;
        outY = line * lineH;
    };
    auto posAt = [&](float mx, float my) {
        int line = std::max(0, (int)std::floor((my - inner.y + sy) / lineH));
        int col = std::max(0, (int)std::floor((mx - inner.x + sx) / std::max(0.1f, cw)));
        return ed::posFromLineCol(tx.buf, len, line, col);
    };

    const bool inside = box.contains(in.mx, in.my);
    if (in.leftPressed) {
        if (inside) {
            const bool was = tx.focused;
            tx.focused = true;
            tx.dragging = true;
            tx.caret = posAt(in.mx, in.my);
            if (!in.shiftDown || !was) tx.sel = tx.caret;
            tx.blink = 0.f;
        } else if (tx.focused) {
            tx.focused = false;
            tx.dragging = false;
        }
    }
    if (tx.dragging) {
        if (in.leftDown) {
            tx.caret = posAt(in.mx, in.my);
        } else {
            tx.dragging = false;
        }
    }

    int lines = ed::lineCount(tx.buf, len);
    float totalH = lines * lineH;
    float maxSy = std::max(0.f, totalH - contentH);

    bool wheelUsed = false;
    if (inside && in.wheelDelta != 0.f) {
        wheelUsed = true;
        sy = std::clamp(sy - in.wheelDelta * 36.f, 0.f, maxSy);
    }

    if (tx.focused) {
        const bool ctrl = in.ctrlDown;
        const bool shift = in.shiftDown;

        if (ctrl && in.keysPressed['A']) { tx.sel = 0; tx.caret = len; }
        if (ctrl && in.keysPressed['C']) ed::copySelection(tx);
        if (ctrl && in.keysPressed['X']) {
            ed::copySelection(tx);
            ed::eraseRange(tx);
        }
        if (ctrl && in.keysPressed['V']) {
            std::string p = ed::pasteText();
            if (!p.empty()) ed::replaceRange(tx, std::min(tx.caret, tx.sel), std::max(tx.caret, tx.sel), p);
        }

        if (in.backspacePressed) {
            if (tx.caret != tx.sel) {
                ed::eraseRange(tx);
            } else {
                int prev = ed::u8Prev(tx.buf, tx.caret);
                if (prev != tx.caret) ed::replaceRange(tx, prev, tx.caret, {});
            }
            tx.blink = 0.f;
        }
        if (in.delPressed) {
            if (tx.caret != tx.sel) {
                ed::eraseRange(tx);
            } else {
                int next = ed::u8Next(tx.buf, tx.caret, len);
                if (next != tx.caret) ed::replaceRange(tx, tx.caret, next, {});
            }
            tx.blink = 0.f;
        }
        if (in.enterPressed) {
            ed::replaceRange(tx, std::min(tx.caret, tx.sel), std::max(tx.caret, tx.sel), "\n");
            tx.blink = 0.f;
        }
        for (wchar_t wc : in.typedChars) {
            if (wc < 32) continue;
            std::string s = ed::utf8FromWide(std::wstring(1, wc));
            if (s.empty()) continue;
            ed::replaceRange(tx, std::min(tx.caret, tx.sel), std::max(tx.caret, tx.sel), s);
            tx.blink = 0.f;
        }

        auto moveTo = [&](int pos, bool keep) {
            tx.caret = pos;
            if (!keep) tx.sel = pos;
            tx.blink = 0.f;
        };

        if (in.leftPressedK)  moveTo(ed::u8Prev(tx.buf, tx.caret), shift);
        if (in.rightPressedK) moveTo(ed::u8Next(tx.buf, tx.caret, len), shift);
        if (in.upPressed) {
            int ls = ed::lineStart(tx.buf, tx.caret);
            int col = tx.caret - ls;
            int prevEnd = ls > 0 ? ls - 1 : 0;
            int prevStart = ed::lineStart(tx.buf, prevEnd);
            moveTo(ed::posFromLineCol(tx.buf, len, ed::lineIndex(tx.buf, prevStart), col), shift);
        }
        if (in.downPressed) {
            int ls = ed::lineStart(tx.buf, tx.caret);
            int col = tx.caret - ls;
            int le = ed::lineEnd(tx.buf, tx.caret, len);
            if (le < len) moveTo(ed::posFromLineCol(tx.buf, len, ed::lineIndex(tx.buf, le + 1), col), shift);
        }
        if (in.homePressed) {
            int ls = ed::lineStart(tx.buf, tx.caret);
            moveTo(ctrl ? 0 : ls, shift);
        }
        if (in.endPressed) {
            int le = ed::lineEnd(tx.buf, tx.caret, len);
            moveTo(ctrl ? len : le, shift);
        }
        if (in.pageUpPressed)   sy = std::clamp(sy - contentH, 0.f, maxSy);
        if (in.pageDownPressed) sy = std::clamp(sy + contentH, 0.f, maxSy);
    }

    // Keep the caret on screen after any change.
    {
        float cx, cy;
        caretPx(tx.caret, cx, cy);
        if (cy - sy < 0.f) sy = cy;
        if (cy + lineH - sy > contentH) sy = cy + lineH - contentH;
        if (cx - sx < 0.f) sx = cx;
        if (cx - sx > contentW - cw) sx = cx - (contentW - cw);
        sy = std::clamp(sy, 0.f, maxSy);
        sx = std::max(0.f, sx);
    }

    r.fillRoundedRect(box, 10.f, Color::FromRGB(14, 11, 19, 215));
    r.strokeRoundedRect(box, 10.f, tx.focused ? th.accent.withAlpha(0.55f) : Color::FromRGB(255, 255, 255, 22), 1.f);

    r.pushClip(inner);

    if (len == 0 && !placeholder.empty()) {
        r.drawText(placeholder, Rect{ inner.x, inner.y, inner.w, lineH }, th.textMuted.withAlpha(0.7f), Font::Mono13);
    }

    if (tx.caret != tx.sel) {
        int a = std::min(tx.caret, tx.sel), b = std::max(tx.caret, tx.sel);
        int p = a;
        while (p < b) {
            int le = ed::lineEnd(tx.buf, p, len);
            int segEnd = std::min(le, b);
            int line = ed::lineIndex(tx.buf, p);
            int ls = ed::lineStart(tx.buf, p);
            float x0 = (p - ls) * cw, x1 = (segEnd - ls) * cw;
            r.fillRect(Rect{ inner.x + x0 - sx, inner.y + line * lineH - sy, std::max(2.f, x1 - x0), lineH },
                       th.accent.withAlpha(0.30f));
            if (le >= b) break;
            r.fillRect(Rect{ inner.x + x1 - sx, inner.y + line * lineH - sy, 4.f, lineH },
                       th.accent.withAlpha(0.22f));
            p = le + 1;
        }
    }

    {
        int firstLine = std::max(0, (int)std::floor(sy / lineH) - 1);
        int lastLine = firstLine + (int)std::ceil(contentH / lineH) + 2;
        int p = 0, line = 0;
        while (p <= len && line <= lastLine) {
            int le = ed::lineEnd(tx.buf, p, len);
            if (line >= firstLine) {
                std::string row(tx.buf + p, (size_t)(le - p));
                if (!row.empty()) {
                    r.drawText(row, Rect{ inner.x - sx, inner.y + line * lineH - sy, 4000.f, lineH },
                               th.textBody, Font::Mono13);
                }
            }
            if (le >= len) break;
            p = le + 1;
            ++line;
        }
    }

    if (tx.focused && std::fmod(tx.blink, 1.06f) < 0.58f) {
        float cx, cy;
        caretPx(tx.caret, cx, cy);
        r.fillRect(Rect{ inner.x + cx - sx, inner.y + cy - sy, 1.6f, lineH - 2.f }, th.accentHi);
    }

    r.popClip();

    if (totalH > contentH) {
        float hgt = std::max(24.f, contentH * (contentH / totalH));
        float t = sy / std::max(1.f, totalH - contentH);
        r.fillRoundedRect(Rect{ box.right() - 6.f, inner.y + t * (contentH - hgt), 3.f, hgt }, 1.5f,
                          Color::FromRGB(255, 255, 255, 40));
    }
    {
        float maxW = 0.f;
        int p = 0;
        while (p <= len) {
            int le = ed::lineEnd(tx.buf, p, len);
            maxW = std::max(maxW, (le - p) * cw);
            if (le >= len) break;
            p = le + 1;
        }
        if (maxW > contentW) {
            float wid = std::max(24.f, contentW * (contentW / maxW));
            float t = sx / std::max(1.f, maxW - contentW);
            r.fillRoundedRect(Rect{ inner.x + t * (contentW - wid), box.bottom() - 6.f, wid, 3.f }, 1.5f,
                              Color::FromRGB(255, 255, 255, 34));
        }
    }

    return wheelUsed;
}

} // namespace melora::ui
