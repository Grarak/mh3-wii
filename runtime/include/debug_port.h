// The debug port (development builds on the hosts): a
// TCP line protocol for driving and inspecting a running game.
// --debug-port [HOST:]PORT opens it (127.0.0.1 without HOST); each line is a
// command, each answer one line starting with "ok" or "error".
#pragma once

struct CpuContext;

namespace DebugPort {

// The address the listener opens on the first Step: --debug-port's
// [HOST:]PORT. Without it the port stays closed.
void SetAddress(const char* address);

// Game thread, once a logic step before the tasks run: starts the listener on
// the first call, then runs the queued commands while none is waiting.
void Step(CpuContext* ctx);

} // namespace DebugPort
