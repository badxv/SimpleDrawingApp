#include "LayerHistory.h"
#include <new>
#include <utility>

void LayerHistory::Clear() {
    FreeStack(undoStack_);
    FreeStack(redoStack_);
    maxDepth_ = kMaxDepth;
}

void LayerHistory::FreeStack(std::deque<SnapshotPtr>& stack) {
    stack.clear();
}

void LayerHistory::TrimFront(std::deque<SnapshotPtr>& stack, size_t maxDepth) {
    while (stack.size() > maxDepth) {
        stack.pop_front();
    }
}

size_t LayerHistory::EffectiveMaxDepth(int docWidth, int docHeight) {
    if (docWidth < 1 || docHeight < 1) return kMaxDepth;
    const long long pixels = static_cast<long long>(docWidth) * static_cast<long long>(docHeight);
    // Full layer-stack clones are large; shrink history for bigger canvases.
    if (pixels >= 8LL * 1024 * 1024) return kMinDepth;          // >= 8 MP
    if (pixels >= 2LL * 1024 * 1024) return (kMaxDepth * 2) / 3; // >= 2 MP → 20
    return kMaxDepth;
}

void LayerHistory::RememberDepthFor(const LayerStack& stack) {
    maxDepth_ = EffectiveMaxDepth(stack.Width(), stack.Height());
    if (maxDepth_ < kMinDepth) maxDepth_ = kMinDepth;
    if (maxDepth_ > kMaxDepth) maxDepth_ = kMaxDepth;
}

LayerHistory::SnapshotPtr LayerHistory::Capture(const LayerStack& stack, const SelectionState& selection) {
    try {
        auto snapshot = std::make_unique<Snapshot>();
        snapshot->layers = stack.Clone();
        if (!snapshot->layers) return nullptr;
        if (selection.isFloating) {
            if (!selection.floatBmp || !selection.hasMarquee) return nullptr;
            auto& saved = snapshot->selection;
            saved.floatBmp.reset(selection.floatBmp->Clone(0, 0,
                static_cast<INT>(selection.floatBmp->GetWidth()),
                static_cast<INT>(selection.floatBmp->GetHeight()), PixelFormat32bppARGB));
            if (!saved.floatBmp || saved.floatBmp->GetLastStatus() != Gdiplus::Ok) return nullptr;
            saved.hasMarquee = true;
            saved.isFloating = true;
            saved.x = selection.x;
            saved.y = selection.y;
            saved.w = selection.w;
            saved.h = selection.h;
        }
        return snapshot;
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}

bool LayerHistory::Commit(SnapshotPtr snapshot) {
    if (!snapshot || !snapshot->layers) return false;
    RememberDepthFor(*snapshot->layers);
    try {
        undoStack_.push_back(std::move(snapshot));
    } catch (const std::bad_alloc&) {
        // Mutation may already have happened; stale redo must never be applied.
        // Preserve already-recorded undo entries.
        FreeStack(redoStack_);
        return false;
    }
    TrimFront(undoStack_, maxDepth_);
    FreeStack(redoStack_);
    return true;
}

bool LayerHistory::Push(const LayerStack& stack, const SelectionState& selection) {
    return Commit(Capture(stack, selection));
}

bool LayerHistory::CanUndo() const {
    return !undoStack_.empty();
}

bool LayerHistory::CanRedo() const {
    return !redoStack_.empty();
}

bool LayerHistory::Undo(LayerStack& stack, SelectionState& selection) {
    if (undoStack_.empty()) return false;
    auto current = Capture(stack, selection);
    if (!current) return false;
    RememberDepthFor(stack);
    try {
        redoStack_.push_back(std::move(current));
    } catch (const std::bad_alloc&) {
        return false;
    }
    auto previous = std::move(undoStack_.back());
    undoStack_.pop_back();
    stack.TakeFrom(previous->layers.get());
    selection = std::move(previous->selection);
    TrimFront(redoStack_, maxDepth_);
    return true;
}

bool LayerHistory::Redo(LayerStack& stack, SelectionState& selection) {
    if (redoStack_.empty()) return false;
    auto current = Capture(stack, selection);
    if (!current) return false;
    RememberDepthFor(stack);
    try {
        undoStack_.push_back(std::move(current));
    } catch (const std::bad_alloc&) {
        return false;
    }
    auto next = std::move(redoStack_.back());
    redoStack_.pop_back();
    stack.TakeFrom(next->layers.get());
    selection = std::move(next->selection);
    TrimFront(undoStack_, maxDepth_);
    return true;
}
