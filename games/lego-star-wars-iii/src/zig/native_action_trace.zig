const s = @import("reaction_state.zig");
pub export var native_action_trace_resume: usize = 0x89e437;
pub export var clonewars_native_action_trace_debug: [2]u32 = .{ 0, 2048 };
pub export var clonewars_native_action_trace_entries: [2048][16]u32 = @splat(@splat(0));
pub export fn native_action_trace_record(state: usize, next: u32, caller: usize) void {
    const saved = s.win.GetLastError();
    defer s.win.SetLastError(saved);
    if (!s.active or state < 0x260) return;
    var op: s.Lease = undefined;
    if (!s.get(&op) or op.cohort.thread != s.win.GetCurrentThreadId()) return;
    const actor = state - 0x260;
    if (!s.valid(actor, 0x1440)) return;
    const character = s.read(u16, actor + 0xdc0);
    switch (s.journal.frame.?.level) {
        12 => {
            if (next & 65535 != 65535 and next & 65535 != 116 and next & 65535 != 11) return;
            if (character != 119 and character != 189 and character != 235) return;
        },
        71 => {
            if (character != 321 and character != 333) return;
            if (next & 65535 != 114 and s.read(u16, actor + 0x2f4) != 114) return;
        },
        73 => {
            if (character == 321) {
                if (next & 65535 != 27 and s.read(u16, actor + 0x2f4) != 27) return;
            } else if (character != 201 and character != 333) return;
        },
        64 => {
            if (s.read(u32, actor + 0x50) & 0x200 == 0) return;
        },
        else => return,
    }
    const count = clonewars_native_action_trace_debug[0];
    clonewars_native_action_trace_entries[count % 2048] = .{ count, op.cohort.epoch, op.cohort.sequence, s.read(u32, 0xfb4b6c), @truncate(caller), @truncate(actor), character, s.read(u16, actor + 0x2f4), next & 65535, s.read(u16, actor + 0x2e8), s.read(u32, actor + 0x2a0), s.read(u8, actor + 0x2fa), s.read(u8, actor + 0xdde), s.read(u32, actor + 0x50), s.read(u32, 0xfb4b74), s.read(u8, actor + 0x309) };
    clonewars_native_action_trace_debug[0] +%= 1;
}
pub export var clonewars_vindi_random_count: u32 = 0;
pub export var clonewars_vindi_random_entries: [256][7]u32 = @splat(@splat(0));

pub fn installVindiRandomTrace() void {
    const hooks = @import("hook_transaction.zig");
    _ = hooks.apply(&.{.{
        .address = 0x6d51b0,
        .expected = "\xe9\x4b\xdf\xe9\xff",
        .target = @intFromPtr(&traceVindiRandom),
    }});
}

fn traceVindiRandom(_: usize, _: usize, context: usize) callconv(.c) f32 {
    const saved_error = s.win.GetLastError();
    defer s.win.SetLastError(saved_error);
    const native: *const fn () callconv(.c) f32 = @ptrFromInt(0x573100);
    var op: s.Lease = undefined;
    if (!s.active or !s.get(&op) or s.journal.frame.?.level != 73 or
        !s.valid(context, 8)) return native();
    const actor = s.read(usize, context + 4);
    if (!s.valid(actor, 0x1440) or s.read(u16, actor + 0xdc0) != 201) return native();
    const seed = s.read(u32, 0xea178c);
    const result = native();
    if (s.live(&op)) {
        const count = clonewars_vindi_random_count;
        clonewars_vindi_random_entries[count % 256] = .{
            count, op.cohort.epoch, op.cohort.sequence, s.read(u32, 0xfb4b6c), seed,
            s.read(u32, 0xea178c), @bitCast(result),
        };
        clonewars_vindi_random_count = count +% 1;
    }
    return result;
}

comptime {
    asm (
        \\.text
        \\.globl _native_action_trace_thunk
        \\_native_action_trace_thunk:
        \\pushfl
        \\pushal
        \\movl %esp,%edx
        \\subl $544,%esp
        \\andl $-16,%esp
        \\movl %edx,512(%esp)
        \\fxsave (%esp)
        \\movl %fs:0x34,%eax
        \\movl %eax,520(%esp)
        \\fninit
        \\movl $0x1f80,516(%esp)
        \\ldmxcsr 516(%esp)
        \\pushl 36(%edx)
        \\pushl 44(%edx)
        \\pushl 40(%edx)
        \\cld
        \\call _native_action_trace_record
        \\addl $12,%esp
        \\fxrstor (%esp)
        \\movl 520(%esp),%eax
        \\movl %eax,%fs:0x34
        \\movl 512(%esp),%esp
        \\popal
        \\popfl
        \\pushl %esi
        \\movl 8(%esp),%esi
        \\testl %esi,%esi
        \\jmp *_native_action_trace_resume
    );
}
