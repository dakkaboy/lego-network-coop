const std = @import("std");
const p = @import("protocol.zig");
const s = @import("physics_state.zig");
const win = @import("win32.zig");
const validate = @import("physics_validation.zig").valid;
const pool = 0xfb3358;
const pool_cursor = 0xfb30b0;
pub const register_site = 0x825cb0;
const update_site = 0x8860ce;
const count = 8;
const Raw = [16]u32;
const Mark = union(enum) {
    positioned: struct { position: [3]u32, seed: u16, mask: u32 },
    shock: struct { owner: usize, seed: u16 },
};
var marks: [count]?Mark = @splat(null);
var epoch: u32 = 0;
var release: u32 = 0;
var sequence: u32 = 0;
var update: u32 = 0;
pub export var clonewars_blue_shadow_blast_debug: [4]u32 = @splat(0);
pub export var clonewars_shock_blast_debug: [4]u32 = @splat(0);

extern fn blue_shadow_blast_register_thunk() void;
extern fn blue_shadow_blast_update_thunk() void;
extern fn entities_actor(u32, u32) usize;
extern fn entities_observed_identity(usize, *u32, *u32) c_int;
export const blue_shadow_blast_native: usize = register_site + register_prefix.len;
export const blue_shadow_blast_continue: usize = 0x8860dc;
pub const register_prefix = "\x55\x8b\xec\x83\xe4\xf0";
pub const update_prefix = "\x8b\x5c\x24\x10\xbe\x78\x33\xfb\x00\xbf\x08\x00\x00\x00";
pub fn install() bool {
    return @import("hook_transaction.zig").apply(&.{
        .{ .address = register_site, .expected = register_prefix, .target = @intFromPtr(&blue_shadow_blast_register_thunk) },
        .{ .address = update_site, .expected = update_prefix, .target = @intFromPtr(&blue_shadow_blast_update_thunk) },
    });
}
fn ready() bool {
    if (!s.live() or s.failed) return false;
    const level = s.frame.?.level;
    if (level != 16 and level != 70 and level != 71 and level != 73) return false;
    const key = &s.lease.cohort;
    if (epoch != key.epoch or release != key.release) {
        marks = @splat(null);
        sequence = 0;
        epoch = key.epoch;
        release = key.release;
    }
    if (sequence != key.sequence) {
        sequence = key.sequence;
        update = 0;
    }
    return true;
}
fn address(slot: usize) usize {
    return pool + slot * @sizeOf(Raw);
}
fn mark(words: *const Raw, shock: bool) Mark {
    const seed: u16 = @truncate(words[12]);
    return if (shock) .{ .shock = .{ .owner = words[2], .seed = seed } } else .{ .positioned = .{ .position = words[4..7].*, .seed = seed, .mask = words[10] } };
}
fn active(words: *const Raw) bool {
    return @as(f32, @bitCast(words[8])) < @as(f32, @bitCast(words[9]));
}
fn matches(slot: usize, words: *const Raw) bool {
    return sameBlast(marks[slot] orelse return false, words);
}
fn sameBlast(known: Mark, words: *const Raw) bool {
    const seed: u16 = @truncate(words[12]);
    return switch (known) {
        .positioned => |blast| words[10] == blast.mask and blast.seed == seed and std.mem.eql(u32, &blast.position, words[4..7]),
        .shock => |shock| words[10] == 0x180041 and shock.seed == seed and shock.owner == words[2],
    };
}
fn guestMask(words: *const Raw) [2]u32 {
    const source: u64 = @bitCast(words[0..2].*);
    var mask: [2]u32 = @splat(0);
    if (source == 0) return mask;
    const frame = s.frame.?;
    // Native blast bits identify the actor's local pool slot.
    for (frame.actors[0..frame.actor_count]) |*actor| {
        if (actor.slot >= 64 or source & (@as(u64, 1) << @as(u6, @intCast(actor.slot))) == 0) continue;
        const local = entities_actor(actor.slot, actor.generation);
        if (local == 0 or !win.accessible(local + 0x1090, 8, false)) continue;
        const bits = win.load([2]u32, local + 0x1090);
        mask[0] |= bits[0];
        mask[1] |= bits[1];
    }
    return mask;
}
fn shockOwner(actor: usize) bool {
    if (!win.accessible(actor, 0x1440, false)) return false;
    const character = win.load(u16, actor + 0xdc0);
    return character == 156 or character == 160;
}
export fn blue_shadow_blast_register(stack: usize, source: usize) void {
    const saved = win.GetLastError();
    defer win.SetLastError(saved);
    const slot = win.load(u32, pool_cursor);
    if (slot >= count) {
        if (ready()) _ = s.fail(30, null, null);
        return;
    }
    marks[slot] = null;
    if (!ready() or !win.accessible(stack, 36, false)) return;
    const args = win.load([9]u32, stack);
    const seed: u16 = @truncate(win.load(u32, 0xe637b4) *% 0x24cd +% 1);
    if (s.frame.?.level == 16) {
        if (args[0] == 0x456fb0 and args[2] == 0x3f800000 and args[3] == 0x3f000000 and args[5] == 0xce99e0 and
            args[6] == 0x180041 and args[7] == 0xffffffff and args[8] == 0 and shockOwner(args[4]))
        {
            marks[slot] = .{ .shock = .{ .owner = args[4], .seed = seed } };
            clonewars_shock_blast_debug[0] +%= 1;
        }
        return;
    }
    if (args[3] != 0x3f000000 or args[5] != 0xce99e0 or args[8] != 0 or !win.accessible(args[1], 12, false)) return;
    if (s.frame.?.level != 73) {
        if (args[0] != 0x456fb0 or args[2] != 0x3f800000 or args[6] != 0x180041 or args[7] != 0xffffffff or
            args[4] == 0 or !win.accessible(args[4], 0x1440, false) or win.load(u16, args[4] + 0xdc0) != 156) return;
        const z = win.load(f32, args[1] + 8);
        if (!(z > 10 and z < 24)) return;
    } else {
        if (args[0] != 0x86507b or args[2] != 0x3ecccccc or args[4] != 0 or args[6] != 0x4025 or
            !win.accessible(source, 0x40, false) or win.load(u32, source) != 0xad953c) return;
        const name = win.load([11]u8, source + 0x30);
        if (!std.mem.startsWith(u8, &name, "iVindi_Can_")) return;
    }
    marks[slot] = .{ .positioned = .{ .position = win.load([3]u32, args[1]), .seed = seed, .mask = args[6] } };
    clonewars_blue_shadow_blast_debug[0] +%= 1;
}
export fn blue_shadow_blast_update() void {
    const saved = win.GetLastError();
    defer win.SetLastError(saved);
    if (!ready()) return;
    const shock = s.frame.?.level == 16;
    const kind = if (shock) p.SYNC_PHYSICS_SHOCK_BLAST else p.SYNC_PHYSICS_BLUE_SHADOW_BLAST;
    const debug = if (shock) &clonewars_shock_blast_debug else &clonewars_blue_shadow_blast_debug;
    update += 1;
    const clock = win.load(u32, 0xfb4b6c);
    for (0..count) |slot| {
        const words = win.load(Raw, address(slot));
        if (!active(&words) or !matches(slot, &words)) marks[slot] = null;
    }
    if (s.host) {
        for (0..count) |slot| {
            var words = win.load(Raw, address(slot));
            if (!active(&words) or !matches(slot, &words)) continue;
            var choice = std.mem.zeroes(p.SyncPhysicsChoice);
            choice.kind = @intCast(kind);
            choice.site = update_site;
            if (shock and entities_observed_identity(words[2], &words[2], &words[3]) == 0) {
                _ = s.fail(30, &choice, null);
                return;
            }
            choice.payload.blast = .{ .clock = clock, .update = update, .slot = @intCast(slot), .words = words };
            if (!shock and words[10] == 0x180041) {
                var owner_slot: u32 = 0;
                var generation: u32 = 0;
                if (words[2] == 0 or entities_observed_identity(words[2], &owner_slot, &generation) == 0 or
                    owner_slot >= p.SYNC_MAX_ACTORS or generation == 0)
                {
                    _ = s.fail(30, &choice, null);
                    return;
                }
                choice.payload.blast.words[2] = owner_slot + 1;
                choice.payload.blast.words[15] = generation;
            }
            if (!validate(&choice) or !s.record(choice)) {
                _ = s.fail(30, &choice, null);
                return;
            }
            debug[1] +%= 1;
        }
        return;
    }
    var received: std.StaticBitSet(count) = .empty;
    var host_slots: std.StaticBitSet(count) = .empty;
    const frame = s.frame.?;
    var index = s.cursor;
    while (index < frame.physics_choice_count) : (index += 1) {
        if (!s.pending(index)) continue;
        const entry = &frame.physics_choices[index];
        // Debris effects can be dispatched on either side of the native blast update.
        if (shock and entry.kind != kind) break;
        switch (entry.kind) {
            p.SYNC_PHYSICS_BREAKUP_LAUNCH, p.SYNC_PHYSICS_BREAKUP_BASIS, p.SYNC_PHYSICS_BREAKUP_SCALE, p.SYNC_PHYSICS_AXIS_SPIN, p.SYNC_PHYSICS_EFFECT_BIRTH => continue,
            p.SYNC_PHYSICS_BLUE_SHADOW_BLAST, p.SYNC_PHYSICS_SHOCK_BLAST => if (entry.kind != kind) break,
            else => break,
        }
        const blast = &entry.payload.blast;
        if (blast.update > update) break;
        const mask: u32 = if (frame.level == 73) 0x4025 else 0x180041;
        if (blast.words[10] != mask or !validate(entry) or blast.clock != clock or blast.update != update or host_slots.isSet(blast.slot)) {
            _ = s.fail(30, null, entry);
            return;
        }
        var slot: usize = blast.slot;
        const local = win.load(Raw, address(slot));
        if (received.isSet(slot) or (active(&local) and !matches(slot, &local))) {
            // A laboratory canister and a native 0x4027 effect can allocate one slot earlier on the guest.
            const previous = (slot + count - 1) % count;
            const candidate = win.load(Raw, address(previous));
            if (frame.level != 73 or received.isSet(slot) or local[10] != 0x4027 or received.isSet(previous) or
                !sameBlast(mark(&blast.words, false), &candidate) or (active(&candidate) and !matches(previous, &candidate)))
            {
                _ = s.fail(30, null, entry);
                return;
            }
            slot = previous;
        }
        var words = blast.words;
        if (shock) {
            const owner = entities_actor(words[2], words[3]);
            if (!shockOwner(owner)) {
                _ = s.fail(30, null, entry);
                return;
            }
            words[2] = owner;
            words[3] = 0;
        }
        words[0..2].* = guestMask(&blast.words);
        if (!shock and mask == 0x180041) {
            words[2] = entities_actor(words[2] - 1, words[15]);
            words[15] = 0;
            if (words[2] == 0 or !win.accessible(words[2], 0x1440, false) or win.load(u16, words[2] + 0xdc0) != 156) {
                _ = s.fail(30, null, entry);
                return;
            }
        }
        if (!s.live()) return;
        win.store(Raw, address(slot), words);
        marks[slot] = mark(&words, shock);
        host_slots.set(blast.slot);
        received.set(slot);
        s.consumeIndex(index);
        debug[2] +%= 1;
    }
    for (0..count) |slot| {
        if (received.isSet(slot)) continue;
        const words = win.load(Raw, address(slot));
        if (!active(&words) or !matches(slot, &words)) continue;
        win.store(u32, address(slot) + 0x20, words[9]);
        marks[slot] = null;
        debug[3] +%= 1;
    }
}

const preserve =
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
        \\.globl _blue_shadow_blast_register_thunk
        \\_blue_shadow_blast_register_thunk:
        \\
    ++ preserve ++
        \\    subl $8,%esp
        \\    pushl 4(%edx)
        \\    leal 36(%edx),%eax
        \\    pushl %eax
        \\    call _blue_shadow_blast_register
        \\    addl $16,%esp
        \\
    ++ restore ++
        \\    pushl %ebp
        \\    movl %esp,%ebp
        \\    andl $-16,%esp
        \\    jmp *_blue_shadow_blast_native
        \\.globl _blue_shadow_blast_update_thunk
        \\_blue_shadow_blast_update_thunk:
        \\
    ++ preserve ++
        \\    call _blue_shadow_blast_update
        \\
    ++ restore ++
        \\    movl 16(%esp),%ebx
        \\    movl $0xfb3378,%esi
        \\    movl $8,%edi
        \\    jmp *_blue_shadow_blast_continue
    );
}
