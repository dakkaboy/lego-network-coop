const std = @import("std");
const p = @import("protocol.zig");
const s = @import("cadence_state.zig");

pub const AimTarget = extern struct {
    actor: usize,
    kind: u32,
    position: [3]f32,
};

pub extern fn lair_box_aim_thunk() void;
export const lair_box_aim_found: usize = 0x82ce2d;
export const lair_box_aim_missing: usize = 0x82ce94;
pub export var clonewars_lair_box_aim_debug: [4]u32 = @splat(0);

fn bossBox(pointer: usize) bool {
    const body = @import("force_primary_target.zig").sceneBody(pointer);
    if (!s.valid(body, 0x30)) return false;
    const label = s.read(usize, body + 0x1c);
    const expected = "boxofgrapples\x00";
    return s.valid(label, expected.len) and std.mem.eql(u8, @as([*]const u8, @ptrFromInt(label))[0..expected.len], expected);
}

pub export fn lair_box_aim(caster: usize, force: usize, target: *AimTarget, aim: *[4]f32, caller: usize, result: u32) c_int {
    const saved_error = s.win.GetLastError();
    defer s.win.SetLastError(saved_error);
    const local: c_int = @intFromBool(@as(u8, @truncate(result)) != 0);
    const stage: u16 = switch (caller) {
        0x84b791 => 0,
        0x84bf41 => 1,
        else => return local,
    };
    var lease: s.Lease = undefined;
    if (!s.ready(&lease) or s.journal.frame.?.level != 36 or !s.valid(caster, 0x1440) or
        (caster != s.read(usize, 0xfb4940) and caster != s.read(usize, 0xfb4944)) or !bossBox(force)) return local;
    var state = std.mem.zeroes(p.SyncLairBoxAim);
    state.clock = s.read(u32, 0xfb4b6c);
    var choice = local;
    if (s.journal.host != 0 and local != 0) {
        const actor = target.actor;
        if (target.kind & 0xf == 2 and s.valid(actor, 0x1440) and
            s.entities_observed_identity(actor, &state.target_slot, &state.target_generation) != 0 and
            @import("validation.zig").finite(target.position) and @import("validation.zig").finite(aim.*))
        {
            state.kind = target.kind;
            state.position = target.position;
            state.aim = aim.*;
        } else {
            // Targets outside the actor pool retain the native behavior.
            choice = 2;
            state.target_slot = 0;
            state.target_generation = 0;
        }
    }
    const selected = @import("cadence_gate.zig").apply(caster, p.SYNC_ACTOR_LAIR_BOX_AIM, stage, 0, choice, @ptrCast(&state), &clonewars_lair_box_aim_debug);
    if (!s.live(&lease) or s.journal.host != 0 or selected == 2) return local;
    if (selected == 0) return 0;
    const actor = s.entities_actor(state.target_slot, state.target_generation);
    if (!s.valid(actor, 0x1440) or !s.live(&lease)) {
        if (s.live(&lease)) {
            s.journal.failed = 11;
            s.failed(&lease, caster, null, 11);
        }
        return 0;
    }
    target.* = .{ .actor = actor, .kind = state.kind, .position = state.position };
    aim.* = state.aim;
    return 1;
}

comptime {
    asm (
        \\.text
        \\.globl _lair_box_aim_thunk
        \\_lair_box_aim_thunk:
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
        \\    subl $8,%esp
        \\    pushl 28(%edx)
        \\    pushl 4(%ebp)
        \\    leal 68(%edx),%eax
        \\    pushl %eax
        \\    leal 140(%edx),%eax
        \\    pushl %eax
        \\    pushl 0(%edx)
        \\    pushl 4(%edx)
        \\    call _lair_box_aim
        \\    addl $32,%esp
        \\    fxrstor (%esp)
        \\    movl 512(%esp),%esp
        \\    movl %eax,28(%esp)
        \\    popal
        \\    popfl
        \\    testb %al,%al
        \\    jz 1f
        \\    movl 0x68(%esp),%eax
        \\    movl 0x6c(%esp),%ecx
        \\    jmp *_lair_box_aim_found
        \\1:  jmp *_lair_box_aim_missing
    );
}
