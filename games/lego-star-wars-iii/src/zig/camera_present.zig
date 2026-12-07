const std = @import("std");
const s = @import("camera_state.zig");
const gpu = @import("camera_gpu.zig");
const observe = @import("camera_observe.zig");
const order = @import("camera_order.zig");
const preload = @import("preload_presentation.zig");
const com = @import("com.zig");
const log = @import("camera_log.zig").line;
var rate_started: u32 = 0;
var rate_frames: u32 = 0;
const DrawIndexed = *const fn (usize, u32, i32, u32, u32, u32, u32) callconv(.winapi) i32;
const Clear = *const fn (usize, u32, usize, u32, u32, f32, u32) callconv(.winapi) i32;
var original_draw_indexed: DrawIndexed = undefined;
var original_clear: Clear = undefined;
var viewport_extent: [2]u32 = .{ 0, 0 };
var draw_extent: [2]u32 = .{ 0, 0 };
var color_clears: u32 = 0;
var hub_scene_presented = false;
pub export var clonewars_hub_portrait_frames_held: u32 = 0;
pub export var clonewars_cinematic_frames_held: u32 = 0;

pub fn viewportChanged(device: usize, viewport: *const s.Viewport) void {
    if (device != s.game_device or !s.background_capture) return;
    viewport_extent = .{ viewport.x +| viewport.width, viewport.y +| viewport.height };
}

fn drawIndexed(device: usize, kind: u32, base: i32, min: u32, vertices: u32, start: u32, count: u32) callconv(.winapi) i32 {
    if (device == s.game_device) {
        draw_extent[0] = @max(draw_extent[0], viewport_extent[0]);
        draw_extent[1] = @max(draw_extent[1], viewport_extent[1]);
    }
    return original_draw_indexed(device, kind, base, min, vertices, start, count);
}

fn clear(device: usize, count: u32, rects: usize, flags: u32, color: u32, z: f32, stencil: u32) callconv(.winapi) i32 {
    if (device == s.game_device and flags & 1 != 0) color_clears +|= 1;
    return original_clear(device, count, rects, flags, color, z, stencil);
}

fn holdPortraitFrame(device: usize) bool {
    const root = s.load(usize, 0xfb2e60);
    const active_hub = s.game_sync_status() == 2 and s.game_current_level() == 3 and
        s.readable(root, 0x1b7c) and s.load(i32, root + 0x1b78) == 14 and
        s.load(i32, 0xe6e61c) < 0 and s.load(u8, 0xfbc161) == 0;
    // The bridge can submit the two portrait atlas tiles as a standalone frame.
    // Keep the last complete frame through one such submission, then require a fresh scene.
    const hold = active_hub and hub_scene_presented and color_clears == 1 and
        draw_extent[0] == 320 and draw_extent[1] == 184 and
        com.method(*const fn (usize) callconv(.winapi) i32, device, 3)(device) == 0;
    hub_scene_presented = active_hub and s.trace_width > 320 and s.trace_height > 184 and
        draw_extent[0] >= s.trace_width and draw_extent[1] >= s.trace_height;
    return hold;
}

fn addedWork(device: usize, portrait: bool, repeat_scene: bool) bool {
    if (device != s.game_device) return false;
    s.clonewars_camera_threads[0] = s.win.GetCurrentThreadId();
    s.network_window_update();
    if (comptime @hasDecl(@import("root"), "native_title")) @import("root").native_title.update();
    s.trace_frame +%= 1;
    if (comptime @hasDecl(@import("root"), "background_loopback")) {
        if (s.background_capture) @import("root").background_loopback.update();
    }
    s.game_sync_inspect();
    if (!portrait) drawFrame(device);
    // Poll input and draw an opened co-op menu even while the world waits.
    const hold = portrait or (repeat_scene and !menuVisible());
    if (!hold) s.capture_frame(device);
    waitForNextFrame();
    return hold;
}

fn menuVisible() bool {
    if (comptime @hasDecl(@import("root"), "native_title")) return @import("overlay.zig").menuVisible();
    return false;
}

fn drawFrame(device: usize) void {
    _ = @import("camera_image.zig").crop(device);
    const preview = s.clonewars_camera_preview;
    if (preview >= 1 and preview <= 8 and s.trace_surfaces[preview - 1] != 0 and s.personalAllowed(s.manager)) {
        var backbuffer: usize = 0;
        if (gpu.backbuffer(device, &backbuffer) >= 0) {
            s.clonewars_camera_debug[4] = @bitCast(gpu.stretch(device, s.trace_surfaces[preview - 1], null, backbuffer, null, 0));
            gpu.release(backbuffer);
        }
    }
    var saved: usize = 0;
    var target: usize = 0;
    var backbuffer: usize = 0;
    if (gpu.stateBlock(device, &saved) >= 0) {
        _ = gpu.capture(saved);
        _ = gpu.target(device, &target);
        if (gpu.backbuffer(device, &backbuffer) >= 0) {
            var description: s.Description = undefined;
            if (gpu.description(backbuffer, &description) >= 0) {
                s.trace_width = description.width;
                s.trace_height = description.height;
                _ = gpu.setTarget(device, backbuffer);
                const viewport = s.Viewport{ .x = 0, .y = 0, .width = description.width, .height = description.height, .min_z = 0, .max_z = 1 };
                _ = gpu.setViewport(device, &viewport);
                if (gpu.begin(device) >= 0) {
                    const hud: [2]s.Hud = std.mem.zeroes([2]s.Hud);
                    s.coop_draw(device, &hud);
                    _ = gpu.end(device);
                }
            }
            gpu.release(backbuffer);
        }
        if (target != 0) {
            _ = gpu.setTarget(device, target);
            gpu.release(target);
        }
        _ = gpu.apply(saved);
        gpu.release(saved);
    }
}

fn waitForNextFrame() void {
    var now: i64 = 0;
    _ = s.platform.QueryPerformanceCounter(&now);
    if (s.frame_deadline > now and s.frame_timer != 0 and s.frequency > 0) {
        const due: i64 = -@divTrunc((s.frame_deadline - now) * 10000000, s.frequency);
        if (due < 0 and s.platform.SetWaitableTimer(s.frame_timer, &due, 0, 0, 0, 0) != 0) _ = s.platform.WaitForSingleObject(s.frame_timer, 100);
    }
    _ = s.platform.QueryPerformanceCounter(&now);
    s.frame_deadline = now + @divTrunc(s.frequency, 60);
    const tick = s.platform.GetTickCount();
    if (rate_started == 0) rate_started = tick;
    rate_frames +%= 1;
    if (tick -% rate_started >= 5000) {
        var buffer: [80]u8 = undefined;
        var writer = std.Io.Writer.fixed(&buffer);
        writer.print("present rate: {d:.1} FPS", .{@as(f64, @floatFromInt(rate_frames)) * 1000.0 / @as(f64, @floatFromInt(tick -% rate_started))}) catch {};
        log(buffer[0..writer.end]);
        rate_frames = 0;
        rate_started = tick;
    }
}
pub fn present(device: usize, source: ?*const s.Rect, destination: ?*const s.Rect, window: usize, dirty: usize) callconv(.winapi) i32 {
    var machine: s.Machine = undefined;
    machine.capture();
    const main_device = device == s.game_device;
    const standard = main_device and source == null and destination == null and window == 0 and dirty == 0;
    const portrait = standard and s.background_capture and holdPortraitFrame(device);
    const submission = if (standard) preload.pending else null;
    const scene_live = if (submission) |entry| s.lan_status() == 3 and
        s.game_current_level() == entry.scene.level and s.load(usize, 0xfb4a20) == entry.scene.world and
        s.load(usize, 0xfb2e60) == entry.scene.root and s.readable(entry.scene.root, 0x1b7c) and
        (s.load(u32, entry.scene.root + 0x1b78) == 13 or (entry.scene.level == 12 and s.load(u32, entry.scene.root + 0x1b78) == 14)) and
        s.load(i32, 0xe6e61c) < 0 else false;
    const repeat_scene = scene_live and preload.overlapsDisplayed(submission.?) and
        com.method(*const fn (usize) callconv(.winapi) i32, device, 3)(device) == 0;
    const hold = addedWork(device, portrait, repeat_scene);
    if (main_device) {
        draw_extent = .{ 0, 0 };
        color_clears = 0;
        preload.pending = null;
        if (!hold) {
            preload.submitted = if (scene_live and submission.?.stage != .waiting and !menuVisible()) submission.?.scene else null;
            preload.displayed = if (preload.submitted != null and submission.?.stage == .completed) preload.submitted else null;
        }
    }
    if (portrait) clonewars_hub_portrait_frames_held +%= 1 else if (hold) clonewars_cinematic_frames_held +%= 1;
    machine.restore();
    if (hold) return 0;
    const result = s.original_present(device, source, destination, window, dirty);
    if (main_device and result < 0) {
        preload.displayed = null;
        preload.submitted = null;
    }
    return result;
}
pub fn reset(device: usize, parameters: usize) callconv(.winapi) i32 {
    var machine: s.Machine = undefined;
    machine.capture();
    viewport_extent = .{ 0, 0 };
    draw_extent = .{ 0, 0 };
    color_clears = 0;
    hub_scene_presented = false;
    preload.displayed = null;
    preload.submitted = null;
    preload.pending = null;
    order.reset();
    s.capture_reset();
    gpu.releaseTraceSurfaces();
    gpu.releaseTargets();
    if (device == s.game_device) s.coop_fonts_lost();
    machine.restore();
    const result = s.original_reset(device, parameters);
    machine.capture();
    if (device == s.game_device and result >= 0) {
        s.coop_fonts_reset();
        install();
    }
    machine.restore();
    return result;
}
fn patchSlot(comptime Function: type, table: usize, index: usize, replacement: Function, original: *Function) void {
    const entry = table + index * 4;
    const target = @intFromPtr(replacement);
    if (s.load(usize, entry) == target) return;
    var protection: u32 = 0;
    if (s.win.VirtualProtect(entry, 4, 4, &protection) == 0) return;
    original.* = @ptrFromInt(s.load(usize, entry));
    s.store(usize, entry, target);
    var unused: u32 = 0;
    _ = s.win.VirtualProtect(entry, 4, protection, &unused);
}
pub fn install() void {
    const device = s.load(usize, 0xf925d4);
    if (device == 0 or !s.readable(device, 4)) return;
    if (s.game_device != 0 and device != s.game_device) {
        preload.displayed = null;
        preload.submitted = null;
        preload.pending = null;
        order.reset();
        s.capture_reset();
        s.coop_release_fonts();
        gpu.releaseTraceSurfaces();
        gpu.releaseTargets();
    }
    s.game_device = device;
    const table = s.load(usize, device);
    if (!s.readable(table, 79 * 4)) return;
    if (s.load(usize, table + 17 * 4) == @intFromPtr(&present)) return;
    patchSlot(s.SetTarget, table, 37, &observe.setTarget, &s.original_set_target);
    patchSlot(s.SetViewport, table, 47, &observe.setViewport, &s.original_set_viewport);
    patchSlot(s.SetScissor, table, 75, &observe.setScissor, &s.original_set_scissor);
    patchSlot(s.SetState, table, 57, &observe.setState, &s.original_set_state);
    if (s.background_capture and s.readable(table, 83 * 4)) {
        patchSlot(DrawIndexed, table, 82, &drawIndexed, &original_draw_indexed);
        patchSlot(Clear, table, 43, &clear, &original_clear);
    }
    s.original_present = @ptrFromInt(s.load(usize, table + 17 * 4));
    if (s.load(usize, table + 16 * 4) != @intFromPtr(&reset)) s.original_reset = @ptrFromInt(s.load(usize, table + 16 * 4));
    _ = s.platform.QueryPerformanceFrequency(&s.frequency);
    if (s.frame_timer == 0) s.frame_timer = s.platform.CreateWaitableTimerExW(0, null, 2, 0x1f0003);
    if (s.frame_timer == 0) s.frame_timer = s.platform.CreateWaitableTimerW(0, 0, null);
    var protection: u32 = 0;
    if (s.win.VirtualProtect(table + 16 * 4, 8, 4, &protection) == 0) return;
    _ = @atomicRmw(usize, @as(*usize, @ptrFromInt(table + 16 * 4)), .Xchg, @intFromPtr(&reset), .seq_cst);
    _ = @atomicRmw(usize, @as(*usize, @ptrFromInt(table + 17 * 4)), .Xchg, @intFromPtr(&present), .seq_cst);
    var unused: u32 = 0;
    _ = s.win.VirtualProtect(table + 16 * 4, 8, protection, &unused);
    log("in-game LAN interface installed; frame limit 60 FPS");
}
