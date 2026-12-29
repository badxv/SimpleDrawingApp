// Native Win32/GDI+ regression tests. Run in an isolated executable directory.
#include "AppState.h"
#include "AppSelection.h"
#include "AppDocument.h"
#include "AppCanvas.h"
#include "AppSession.h"
#include "AbrCommon.h"
#include "FileManager.h"
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

using namespace Gdiplus;

static void Check(bool condition, const char* what) {
    if (!condition) throw std::runtime_error(what);
}
static ARGB Pixel(Bitmap* bmp, int x, int y) {
    Color value;
    Check(bmp && bmp->GetPixel(x, y, &value) == Ok, "read pixel");
    return value.GetValue();
}
static void RectAt(int x, int y, int w, int h) {
    gSel.hasMarquee = true;
    gSel.x = x; gSel.y = y; gSel.w = w; gSel.h = h;
}
static void FloatingDeleteAndHistory() {
    gLayers.Reset(32, 32, RGB(255, 255, 255));
    Check(gLayers.Count() == 2, "initial layers");
    const Color red(255, 255, 0, 0), blue(255, 0, 0, 255);
    SolidBrush r(red), b(blue);
    Check(gLayers.ActiveGraphics()->FillRectangle(&r, 2, 2, 4, 4) == Ok, "draw red");
    Check(gLayers.ActiveGraphics()->FillRectangle(&b, 12, 2, 4, 4) == Ok, "draw blue");
    RectAt(2, 2, 4, 4);
    Check(gHistory.Push(gLayers, gSel), "snapshot before lift");
    LiftSelection();
    Check(gSel.isFloating, "lift");
    gSel.x = 12;
    Check(Pixel(gLayers.ActiveBitmap(), 13, 3) == blue.GetValue(), "destination before delete");
    DeleteSelection(nullptr);
    Check(!gSel.isFloating && !gSel.hasMarquee, "float removed");
    Check(Pixel(gLayers.ActiveBitmap(), 13, 3) == blue.GetValue(), "delete preserves destination");
    Check((Pixel(gLayers.ActiveBitmap(), 3, 3) >> 24) == 0, "lifted source removed");
    UndoDocument(nullptr);
    Check(gSel.isFloating && gSel.x == 12 && gSel.y == 2, "undo restores floating coordinates");
    Check(Pixel(gSel.floatBmp.get(), 1, 1) == red.GetValue(), "undo restores float pixels");
    Check(Pixel(gLayers.ActiveBitmap(), 13, 3) == blue.GetValue(), "undo preserves destination");
    UndoDocument(nullptr);
    Check(!gSel.isFloating && Pixel(gLayers.ActiveBitmap(), 3, 3) == red.GetValue(), "undo move restores original");
    RedoDocument(nullptr);
    Check(gSel.isFloating && gSel.x == 12 && Pixel(gSel.floatBmp.get(), 1, 1) == red.GetValue(), "redo restores move");
    RedoDocument(nullptr);
    Check(!gSel.isFloating && Pixel(gLayers.ActiveBitmap(), 13, 3) == blue.GetValue(), "redo deletes only float");
    gHistory.Clear();
    ClearSelection(false);
    gLayers.Destroy();
}
static void LayerLifetimeAndNoOp() {
    gLayers.Reset(16, 16, RGB(255, 255, 255));
    Check(gLayers.AddLayer() && gLayers.AddLayer(), "add multiple layers");
    gLayers.SetActiveIndex(1);
    Check(gLayers.DeleteActiveLayer(), "erase middle layer");
    Check(gLayers.Resize(24, 16, RGB(255, 255, 255)), "resize");
    Check(gLayers.Rotate90Clockwise(), "rotate");
    Check(gLayers.Width() == 16 && gLayers.Height() == 24, "rotated dimensions");
    Check(gLayers.MergeActiveDown(), "merge");
    Check(gLayers.MoveActiveUp() == false, "pinned background cannot move");
    Check(gLayers.CreateComposite() != nullptr, "composite after replacement");
    gLayers.Destroy();
}
static void Utf8Names() {
    const wchar_t* name = L"\u00e7izim-\u96ea";
    const auto utf8 = NarrowPathSegment(name);
    Check(Utf8ToWide(utf8.c_str()) == name, "UTF8 round trip");
    std::string value(63, 'a');
    value += NarrowPathSegment(L"\u96ea");
    std::string normalized;
    Check(LayerStack::NormalizeLayerName(value.c_str(), normalized), "normalize long name");
    Check(normalized.size() == 63, "truncate at UTF8 boundary");
}
static void UnicodeSessionAndImage() {
    // The runner uses a fresh temp executable folder, not the user's app folder.
    wchar_t exe[MAX_PATH] = {};
    const auto length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    Check(length > 0 && length < MAX_PATH, "test executable location");
    std::wstring dir(exe);
    dir.resize(dir.find_last_of(L"\\/") + 1);
    const std::wstring image = dir + L"\u00e7izim-\u96ea.png";
    const std::wstring ini = dir + L"session.ini";
    Check(GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES, "isolated session file");
    // Start with a legacy ANSI file to test migration, including preservation of other keys.
    Check(WritePrivateProfileStringW(L"Legacy", L"Keep", L"yes", ini.c_str()) != FALSE, "legacy INI fixture");
    auto bitmap = Atelier::MakeBitmap(8, 8, PixelFormat32bppARGB);
    Check(bitmap && SaveCanvasToFile(bitmap.get(), image.c_str()), "save Unicode image");
    Check(LoadImageFromFile(image.c_str()) != nullptr, "open Unicode image");
    SetDocumentPath(image.c_str());
    SetDocumentPath(gDocumentPath); // normal Save passes its own buffer back in
    Check(std::wstring(gDocumentPath) == image, "self-alias save path");
    gRecentDocumentCount = 0;
    gLastDocumentPath[0] = 0;
    LoadSessionState();
    Check(gRecentDocumentCount == 1 && std::wstring(gRecentDocuments[0]) == image, "Unicode recent-file round trip");
    wchar_t keep[16] = {};
    GetPrivateProfileStringW(L"Legacy", L"Keep", L"", keep, 16, ini.c_str());
    Check(std::wstring(keep) == L"yes", "legacy INI key preserved");
}
int main() {
    ULONG_PTR token = 0;
    GdiplusStartupInput input;
    if (GdiplusStartup(&token, &input, nullptr) != Ok) return 1;
    int result = 0;
    try {
        FloatingDeleteAndHistory();
        LayerLifetimeAndNoOp();
        Utf8Names();
        UnicodeSessionAndImage();
        std::puts("Audit regression checks passed.");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Audit regression failed: %s\n", e.what());
        result = 1;
    }
    ClearSelection(false);
    gHistory.Clear();
    DestroyCompositeCache();
    gLayers.Destroy();
    GdiplusShutdown(token);
    return result;
}
