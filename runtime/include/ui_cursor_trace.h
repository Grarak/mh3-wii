// Tracing the reward screen's cursor (issue #34): see ui_cursor_trace.cpp.
// Declared here so the drawing and layer code can call it without the trace's
// own guards; every entry point is a no-op unless MH3_UI_TRACE is set and the
// frame drew the reward screen.
#pragma once

#include "isa/ppc_isa_context.h"

#ifdef MH3_DEVELOPMENT
// The frame's layers are about to draw.
void UiTraceBeginFrame();

// The frame's layers have drawn.
void UiTraceEndFrame();

// 0x802E0B38 is about to resolve `part` of the sprite list `lsp`.
void UiTraceResolve(uint32_t lsp, uint32_t part);

// 0x802E07A4 has drawn `sprite` at `offset`, which put it at x, y.
void UiTraceSpriteDrawn(CpuContext* ctx, uint32_t sprite, uint32_t offset, int32_t x, int32_t y);

// 0x80398834 RewardsCursor is about to run; `work` is the reward screen's own.
void UiTraceRewardsCursor(uint32_t work);
#else
inline void UiTraceBeginFrame() {}
inline void UiTraceEndFrame() {}
inline void UiTraceResolve(uint32_t, uint32_t) {}
inline void UiTraceSpriteDrawn(CpuContext*, uint32_t, uint32_t, int32_t, int32_t) {}
inline void UiTraceRewardsCursor(uint32_t) {}
#endif