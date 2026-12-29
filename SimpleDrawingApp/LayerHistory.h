#pragma once

#include "LayerStack.h"
#include "SelectionState.h"
#include <cstddef>
#include <deque>
#include <memory>

// Snapshot-based undo/redo for layers and floating selection pixels.
class LayerHistory {
public:
    // Soft cap on retained undo (and redo) snapshots. Large canvases use a
    // smaller effective depth so memory stays bounded (see EffectiveMaxDepth).
    static constexpr size_t kMaxDepth = 30;
    static constexpr size_t kMinDepth = 8;

    LayerHistory() = default;
    ~LayerHistory() { Clear(); }

    LayerHistory(const LayerHistory&) = delete;
    LayerHistory& operator=(const LayerHistory&) = delete;

    struct Snapshot {
        std::unique_ptr<LayerStack> layers;
        SelectionState selection;
    };
    using SnapshotPtr = std::unique_ptr<Snapshot>;

    void Clear();
    // Snapshot `stack` now (pre-mutation). Null on OOM.
    static SnapshotPtr Capture(const LayerStack& stack, const SelectionState& selection);
    // Takes ownership; no-op if snapshot is null. Clears the redo stack.
    bool Commit(SnapshotPtr snapshot);
    // Convenience: Capture + Commit in one step (use only when the mutation
    // cannot fail after this call, e.g. stroke begin / clear canvas).
    bool Push(const LayerStack& stack, const SelectionState& selection);

    bool CanUndo() const;
    bool CanRedo() const;
    bool Undo(LayerStack& stack, SelectionState& selection);
    bool Redo(LayerStack& stack, SelectionState& selection);

    size_t UndoCount() const { return undoStack_.size(); }
    size_t RedoCount() const { return redoStack_.size(); }
    static size_t EffectiveMaxDepth(int docWidth, int docHeight);

private:
    std::deque<SnapshotPtr> undoStack_;
    std::deque<SnapshotPtr> redoStack_;

    size_t maxDepth_ = kMaxDepth;

    static void FreeStack(std::deque<SnapshotPtr>& stack);
    static void TrimFront(std::deque<SnapshotPtr>& stack, size_t maxDepth);
    void RememberDepthFor(const LayerStack& stack);
};
