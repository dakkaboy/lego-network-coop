const p = @import("protocol.zig");

pub const capacity = 16;
pub const Tick = extern struct { input: p.SyncPreloadInput, receipt: p.SyncPreloadReceipt };

pub fn cinematic(level: i32, phase: u32) bool {
    return level == 12 and phase == 13;
}

pub const Queue = struct {
    ticks: [capacity]Tick = undefined,
    head: usize = 0,
    len: usize = 0,

    pub fn first(q: *const Queue) ?*const Tick {
        return if (q.len != 0) &q.ticks[q.head] else null;
    }

    pub fn push(q: *Queue, input: *const p.SyncPreloadInput, receipt: *const p.SyncPreloadReceipt) bool {
        if (q.len == capacity) return false;
        q.ticks[(q.head + q.len) % capacity] = .{ .input = input.*, .receipt = receipt.* };
        q.len += 1;
        return true;
    }

    pub fn pop(q: *Queue) void {
        q.head = (q.head + 1) % capacity;
        q.len -= 1;
    }
};
