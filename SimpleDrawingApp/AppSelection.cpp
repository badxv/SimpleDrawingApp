#include "AppSelection.h"
#include "AppState.h"
#include "AppFeatureFlags.h"
#include "SimpleDrawingApp.h"
#include "Resource.h"
#include "AtelierRaii.h"
#include "EventBus.h"
#include "AtelierEvents.h"
#include <windowsx.h>
#include <cmath>
#include <utility>

using namespace Gdiplus;
using Atelier::MakeBitmap;

namespace {

void PublishSelectionChanged(HWND hwnd) {
    EventPayload payload{};
    payload.type = AtelierEvent::SelectionChanged;
    payload.hwnd = hwnd;
    payload.hasSelection = gSel.hasMarquee && gSel.w >= 1 && gSel.h >= 1;
    AppEventBus().Publish(payload);
}

}  // namespace

void DestroySelFloat() {
    gSel.floatBmp.reset();
    gSel.isFloating = false;
}

void ClearSelection(bool stampFloating) {
    Graphics* ag = gLayers.ActiveGraphics();
    if (stampFloating && gSel.isFloating && gSel.floatBmp && ag) {
        ag->DrawImage(gSel.floatBmp.get(), gSel.x, gSel.y);
        InvalidateComposite();
    }
    DestroySelFloat();
    gSel.hasMarquee = false;
    gSel.creating = false;
    gSel.moving = false;
    gSel.x = gSel.y = gSel.w = gSel.h = 0;
    PublishSelectionChanged(nullptr);
}

void NormalizeSelRect(int x0, int y0, int x1, int y1, int& x, int& y, int& w, int& h) {
    int left = (x0 < x1) ? x0 : x1;
    int top = (y0 < y1) ? y0 : y1;
    int right = (x0 > x1) ? x0 : x1;
    int bottom = (y0 > y1) ? y0 : y1;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > DocWidth()) right = DocWidth();
    if (bottom > DocHeight()) bottom = DocHeight();
    x = left;
    y = top;
    w = right - left;
    h = bottom - top;
}

bool SelectionHitTest(int docX, int docY) {
    if (!gSel.hasMarquee || gSel.w < 1 || gSel.h < 1) return false;
    return docX >= gSel.x && docY >= gSel.y
        && docX < gSel.x + gSel.w && docY < gSel.y + gSel.h;
}

Atelier::GdiplusBitmapPtr CloneBitmapRect(Bitmap* src, int x, int y, int w, int h) {
    if (!src || w < 1 || h < 1) return Atelier::GdiplusBitmapPtr();
    Atelier::GdiplusBitmapPtr owned = MakeBitmap(w, h, PixelFormat32bppARGB);
    if (!owned) return Atelier::GdiplusBitmapPtr();
    Graphics g(owned.get());
    g.Clear(Color(0, 0, 0, 0));
    g.DrawImage(src, Rect(0, 0, w, h), x, y, w, h, UnitPixel);
    return owned;
}

void LiftSelection() {
    Bitmap* ab = gLayers.ActiveBitmap();
    Graphics* ag = gLayers.ActiveGraphics();
    if (!gSel.hasMarquee || gSel.isFloating || !ab || !ag) return;
    if (gSel.w < 1 || gSel.h < 1) return;

    DestroySelFloat();
    gSel.floatBmp = CloneBitmapRect(ab, gSel.x, gSel.y, gSel.w, gSel.h);
    if (!gSel.floatBmp) return;

    const Layer* layer = gLayers.ActiveLayer();
    if (layer && layer->isBackground) {
        SolidBrush brush(GdiplusFromColor(gTheme.canvasBg));
        ag->FillRectangle(&brush, gSel.x, gSel.y, gSel.w, gSel.h);
    } else {
        ag->SetCompositingMode(CompositingModeSourceCopy);
        SolidBrush brush(Color(0, 0, 0, 0));
        ag->FillRectangle(&brush, gSel.x, gSel.y, gSel.w, gSel.h);
        ag->SetCompositingMode(CompositingModeSourceOver);
    }
    gSel.isFloating = true;
    InvalidateComposite();
}

void StampFloatingSelection() {
    Graphics* ag = gLayers.ActiveGraphics();
    if (!gSel.isFloating || !gSel.floatBmp || !ag) return;
    ag->DrawImage(gSel.floatBmp.get(), gSel.x, gSel.y);
    DestroySelFloat();
    InvalidateComposite();
}

Atelier::GdiplusBitmapPtr CaptureSelectionPixels() {
    if (!gSel.hasMarquee || gSel.w < 1 || gSel.h < 1) return Atelier::GdiplusBitmapPtr();
    if (gSel.isFloating && gSel.floatBmp) {
        return CloneBitmapRect(gSel.floatBmp.get(), 0, 0, gSel.w, gSel.h);
    }
    return CloneBitmapRect(gLayers.ActiveBitmap(), gSel.x, gSel.y, gSel.w, gSel.h);
}

void SetInternalClipboard(Atelier::GdiplusBitmapPtr bmp) {
    gClipboardBmp = std::move(bmp);
}

bool CopyBitmapToWinClipboard(Bitmap* bmp) {
    if (!bmp) return false;
    HBITMAP hbm = nullptr;
    if (bmp->GetHBITMAP(Color(255, 255, 255, 255), &hbm) != Ok || !hbm) {
        return false;
    }
    if (!OpenClipboard(nullptr)) {
        DeleteObject(hbm);
        return false;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_BITMAP, hbm)) {
        DeleteObject(hbm);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

Atelier::GdiplusBitmapPtr BitmapFromWinClipboard() {
    if (!OpenClipboard(nullptr)) return Atelier::GdiplusBitmapPtr();
    HANDLE handle = GetClipboardData(CF_BITMAP);
    Atelier::GdiplusBitmapPtr out;
    if (handle) {
        // Wrap only long enough to clone; clipboard owns the HBITMAP and it
        // must not be used after CloseClipboard.
        Bitmap wrap(static_cast<HBITMAP>(handle), nullptr);
        if (wrap.GetLastStatus() == Ok) {
            out.reset(wrap.Clone(0, 0, wrap.GetWidth(), wrap.GetHeight(), PixelFormat32bppARGB));
            if (out && out->GetLastStatus() != Ok) {
                out.reset();
            }
        }
    }
    CloseClipboard();
    return out;
}

void DrawSelectionOverlay(Graphics* g) {
    if (!g) return;
    if (!gSel.hasMarquee && !gSel.creating) return;
    if (gSel.w < 1 || gSel.h < 1) return;

    if (gSel.isFloating && gSel.floatBmp) {
        g->DrawImage(
            gSel.floatBmp.get(),
            RectF(
                gSel.x * zoomFactor,
                gSel.y * zoomFactor,
                gSel.w * zoomFactor,
                gSel.h * zoomFactor));
    }

    const float x = gSel.x * zoomFactor;
    const float y = gSel.y * zoomFactor;
    const float selW = MaxFloat(1.0f, gSel.w * zoomFactor);
    const float selH = MaxFloat(1.0f, gSel.h * zoomFactor);
    const RectF box(x, y, selW, selH);

    // Soft exterior veil (PS-like focus) — warm atelier ink, not cold gray.
    if (IsFeatureEnabled(AppFeature::SelectionExteriorVeil)) {
        const float docW = static_cast<float>(ScaledContentWidth());
        const float docH = static_cast<float>(ScaledContentHeight());
        SolidBrush veil(Color(58, 36, 28, 20));
        if (y > 0.0f) {
            g->FillRectangle(&veil, RectF(0.0f, 0.0f, docW, y));
        }
        if (y + selH < docH) {
            g->FillRectangle(&veil, RectF(0.0f, y + selH, docW, docH - (y + selH)));
        }
        if (x > 0.0f) {
            g->FillRectangle(&veil, RectF(0.0f, y, x, selH));
        }
        if (x + selW < docW) {
            g->FillRectangle(&veil, RectF(x + selW, y, docW - (x + selW), selH));
        }
    }

    // Crisp under-rule so ants read on any canvas tone.
    Pen under(Color(200, GetRValue(gTheme.ink), GetGValue(gTheme.ink), GetBValue(gTheme.ink)), 1.35f);
    g->DrawRectangle(&under, box);

    // Marching ants: ink + parchment (high contrast), gilt hairline for atelier.
    REAL dashPattern[2] = { 5.0f, 4.0f };
    Pen antDark(Color(255, GetRValue(gTheme.ink), GetGValue(gTheme.ink), GetBValue(gTheme.ink)), 1.15f);
    antDark.SetDashStyle(DashStyleCustom);
    antDark.SetDashPattern(dashPattern, 2);
    antDark.SetDashOffset(gSelAntOffset);

    Pen antLight(Color(255, 250, 244, 230), 1.15f);
    antLight.SetDashStyle(DashStyleCustom);
    antLight.SetDashPattern(dashPattern, 2);
    antLight.SetDashOffset(gSelAntOffset + dashPattern[0]);

    g->DrawRectangle(&antDark, box);
    g->DrawRectangle(&antLight, box);

    Pen gilt(Color(170, GetRValue(gTheme.accent), GetGValue(gTheme.accent), GetBValue(gTheme.accent)), 1.0f);
    g->DrawRectangle(&gilt, RectF(box.X - 0.5f, box.Y - 0.5f, box.Width + 1.0f, box.Height + 1.0f));

    // Corner handles — small gilt plates (transform affordance, atelier-scaled).
    const float hs = 3.6f;
    const PointF corners[4] = {
        { box.X, box.Y },
        { box.X + box.Width, box.Y },
        { box.X, box.Y + box.Height },
        { box.X + box.Width, box.Y + box.Height }
    };
    SolidBrush handleFill(Color(235, GetRValue(gTheme.chromeElevated), GetGValue(gTheme.chromeElevated), GetBValue(gTheme.chromeElevated)));
    Pen handleRim(Color(230, GetRValue(gTheme.accentDeep), GetGValue(gTheme.accentDeep), GetBValue(gTheme.accentDeep)), 1.1f);
    for (const PointF& c : corners) {
        RectF h(c.X - hs, c.Y - hs, hs * 2.0f, hs * 2.0f);
        g->FillRectangle(&handleFill, h);
        g->DrawRectangle(&handleRim, h);
    }
}

bool CopySelection(HWND hwnd) {
    Atelier::GdiplusBitmapPtr shot = CaptureSelectionPixels();
    if (!shot) return false;
    CopyBitmapToWinClipboard(shot.get());
    SetInternalClipboard(std::move(shot));
    (void)hwnd;
    return true;
}

void DeleteSelection(HWND hwnd) {
    if (!gSel.hasMarquee || gSel.w < 1 || gSel.h < 1) return;
    EnsureCanvas(hwnd);
    if (!gSel.isFloating && !gLayers.ActiveGraphics()) return;

    // A floating selection is not part of the layer bitmap. Capture both
    // before discarding it, never stamp-and-erase destination pixels.
    if (!gHistory.Push(gLayers, gSel)) return;
    if (gSel.isFloating) {
        DestroySelFloat();
    } else if (Graphics* ag = gLayers.ActiveGraphics(); ag && gSel.w >= 1 && gSel.h >= 1) {
        const Layer* layer = gLayers.ActiveLayer();
        if (layer && layer->isBackground) {
            SolidBrush brush(GdiplusFromColor(gTheme.canvasBg));
            ag->FillRectangle(&brush, gSel.x, gSel.y, gSel.w, gSel.h);
        } else {
            ag->SetCompositingMode(CompositingModeSourceCopy);
            SolidBrush brush(Color(0, 0, 0, 0));
            ag->FillRectangle(&brush, gSel.x, gSel.y, gSel.w, gSel.h);
            ag->SetCompositingMode(CompositingModeSourceOver);
        }
    }
    ClearSelection(false);
    InvalidateComposite();
    MarkDirty(hwnd);
    InvalidateCanvas();
    PublishSelectionChanged(hwnd);
}

void CutSelection(HWND hwnd) {
    if (!gSel.hasMarquee) return;
    if (CopySelection(hwnd)) DeleteSelection(hwnd);
}

void PasteSelection(HWND hwnd) {
    EnsureCanvas(hwnd);
    Atelier::GdiplusBitmapPtr owned;
    if (gClipboardBmp) {
        owned = CloneBitmapRect(
            gClipboardBmp.get(), 0, 0,
            static_cast<int>(gClipboardBmp->GetWidth()),
            static_cast<int>(gClipboardBmp->GetHeight()));
    }
    if (!owned) {
        owned = BitmapFromWinClipboard();
    }
    if (!owned) return;

    ClearSelection(true);
    SetActiveTool(DrawTool::Select);

    const int w = static_cast<int>(owned->GetWidth());
    const int h = static_cast<int>(owned->GetHeight());
    int pasteX = 0;
    int pasteY = 0;
    if (IsFeatureEnabled(AppFeature::PasteAtViewOrigin)) {
        pasteX = static_cast<int>(std::floor(scrollX / zoomFactor));
        pasteY = static_cast<int>(std::floor(scrollY / zoomFactor));
        if (pasteX < 0) pasteX = 0;
        if (pasteY < 0) pasteY = 0;
    }

    if (!gHistory.Push(gLayers, gSel)) return;
    gSel.hasMarquee = true;
    gSel.isFloating = true;
    gSel.floatBmp = std::move(owned);
    gSel.x = pasteX;
    gSel.y = pasteY;
    gSel.w = w;
    gSel.h = h;
    MarkDirty(hwnd);
    InvalidateCanvas();
    PublishSelectionChanged(hwnd);
}

void SelectAll(HWND hwnd) {
    EnsureCanvas(hwnd);
    ClearSelection(true);
    SetActiveTool(DrawTool::Select);
    gSel.hasMarquee = true;
    gSel.x = 0;
    gSel.y = 0;
    gSel.w = DocWidth();
    gSel.h = DocHeight();
    InvalidateCanvas();
    PublishSelectionChanged(hwnd);
}


void Selection_Shutdown() {
    ClearSelection(false);
    gClipboardBmp.reset();
}
