const std = @import("std");
const p = @import("protocol.zig");
const state = @import("physics_state.zig");
const validation = @import("physics_validation.zig");
const win = @import("win32.zig");
const Reader = @import("memory_reader.zig").Reader;

pub const query_site = 0x86657d;
pub const query_prefix = "\x8b\x44\x24\x68\x8b\x4c\x24\x60\x8b\x54\x24\x64";
pub const commit_site = 0x866654;
pub const commit_prefix = "\x8d\x44\x24\x70\x50\x8b\xcf";
pub extern fn landing_socket_query_thunk() void;
pub extern fn landing_socket_commit_thunk() void;
export const landing_socket_query_continue: usize = query_site + query_prefix.len;
export const landing_socket_commit_continue: usize = commit_site + commit_prefix.len;
export const landing_socket_no_match: usize = 0x866500;

fn source(behavior: usize, model: usize, caller: usize) u32 {
    if (caller != 0x86e187 or !state.live() or state.failed or state.frame.?.level != 37) return 0;
    var reader = Reader.init();
    if (!reader.readable(behavior, 0x374) or win.load(usize, behavior) != 0xada2d0) return 0;
    const owner = win.load(usize, behavior + 0x370);
    if (!reader.readable(owner, 0x50) or win.load(usize, owner) != 0xada0ec) return 0;
    const name = win.load([32]u8, owner + 0x30);
    const value = std.mem.sliceTo(&name, 0);
    if (std.mem.eql(u8, value, "assemble_signal")) return 1;
    if (std.mem.eql(u8, value, "loco_AssembleSignal2")) return 2;
    if (!std.mem.eql(u8, value, "locomote1") or !reader.readable(model, 0x40)) return 0;
    const receiver = win.load(usize, model + 0x3c);
    if (!reader.readable(receiver, 0x1a4)) return 0;
    const body = win.load(usize, receiver + 0x1a0);
    if (!reader.readable(body, 0x30) or win.load(usize, body + 0x28) != receiver) return 0;
    const label = win.load(usize, body + 0x1c);
    const plug = "loco_plug3\x00";
    return if (reader.readable(label, plug.len) and std.mem.eql(u8, &win.load([plug.len]u8, label), plug)) 3 else 0;
}

fn recordedSocket(id: u32) ?u32 {
    const frame = state.frame.?;
    for (state.cursor..frame.physics_choice_count) |index| {
        const entry = &frame.physics_choices[index];
        if (entry.kind == p.SYNC_PHYSICS_LANDING_SOCKET and state.pending(@intCast(index)) and
            entry.payload.landing_socket.source == id) return @intCast(index);
    }
    return null;
}

pub export fn landing_socket_query(behavior: usize, position: *align(1) [3]f32, caller: usize, model: usize) u32 {
    const saved = win.GetLastError();
    defer win.SetLastError(saved);
    const id = source(behavior, model, caller);
    if (id == 0 or state.host) return 1;
    const index = recordedSocket(id) orelse return 0;
    // The local game resolves the socket and performs the connection using the host's query input.
    position.* = state.frame.?.physics_choices[index].payload.landing_socket.position;
    return 1;
}

pub export fn landing_socket_commit(behavior: usize, position: *align(1) const [3]f32, caller: usize, model: usize) void {
    const saved = win.GetLastError();
    defer win.SetLastError(saved);
    const id = source(behavior, model, caller);
    if (id == 0) return;
    if (state.host) {
        var choice = std.mem.zeroes(p.SyncPhysicsChoice);
        choice.kind = p.SYNC_PHYSICS_LANDING_SOCKET;
        choice.site = commit_site;
        choice.payload.landing_socket = .{ .clock = win.load(u32, 0xfb4b6c), .source = id, .position = position.* };
        if (!validation.valid(&choice) or !state.record(choice)) _ = state.fail(1, &choice, null);
    } else if (recordedSocket(id)) |index| {
        state.consumeIndex(index);
    }
}

const save =
    \\    pushfl
    \\    pushal
    \\    movl %esp,%edx
    \\    subl $544,%esp
    \\    andl $-16,%esp
    \\    movl %edx,512(%esp)
    \\    fxsave (%esp)
    \\    fninit
    \\    movl $0x1f80,516(%esp)
    \\    ldmxcsr 516(%esp)
    \\    cld
    \\    pushl 16(%edx)
    \\    pushl 4(%ebp)
    \\    movl 12(%edx),%eax
    \\    addl $0x64,%eax
    \\    pushl %eax
    \\    pushl 4(%edx)
    \\
;
const restore =
    \\    fxrstor (%esp)
    \\    movl 512(%esp),%esp
    \\    popal
    \\    popfl
    \\
;

comptime {
    asm (
        \\.text
        \\.globl _landing_socket_query_thunk
        \\_landing_socket_query_thunk:
        \\
    ++ save ++
        \\    call _landing_socket_query
        \\    addl $16,%esp
        \\    testl %eax,%eax
        \\    jz 1f
        \\
    ++ restore ++
        \\    movl 0x68(%esp),%eax
        \\    movl 0x60(%esp),%ecx
        \\    movl 0x64(%esp),%edx
        \\    jmp *_landing_socket_query_continue
        \\1:
        \\
    ++ restore ++
        \\    movl 0x0c(%ebp),%eax
        \\    testl %eax,%eax
        \\    jz 2f
        \\    movl $0,(%eax)
        \\2:
        \\    jmp *_landing_socket_no_match
        \\.globl _landing_socket_commit_thunk
        \\_landing_socket_commit_thunk:
        \\
    ++ save ++
        \\    call _landing_socket_commit
        \\    addl $16,%esp
        \\
    ++ restore ++
        \\    leal 0x70(%esp),%eax
        \\    pushl %eax
        \\    movl %edi,%ecx
        \\    jmp *_landing_socket_commit_continue
    );
}
