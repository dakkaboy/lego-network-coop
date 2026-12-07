const com = @import("com.zig");
const layout = @import("art_layout.zig");
const signal = @import("overlay_signal.zig");

pub const State = struct {
    hovered: i32,
    pressed: i32,
    focused: i32,
    camera: i32,
    lan: i32,
    hub: bool,
    address_invalid: bool,
    fault: bool,
    view: u32,
    weights: [4]f32,
    opening: f32,
    sound_enabled: bool,
    keypad: ?i32 = null,
    gamepad: bool,
    time: u32,
};

const Vertex = extern struct { x: f32, y: f32, z: f32 = 0, rhw: f32 = 1, color: u32 };

fn obj(device: usize, index: usize, value: usize) i32 {
    return com.method(*const fn (usize, usize) callconv(.winapi) i32, device, index)(device, value);
}

fn rs(device: usize, key: u32, value: u32) void {
    _ = com.method(*const fn (usize, u32, u32) callconv(.winapi) i32, device, 57)(device, key, value);
}

fn configure(device: usize, blend: bool) bool {
    _ = obj(device, 92, 0);
    _ = obj(device, 107, 0);
    if (com.method(*const fn (usize, u32) callconv(.winapi) i32, device, 89)(device, 0x44) < 0) return false;
    for ([_][2]u32{ .{ 7, 0 }, .{ 14, 0 }, .{ 15, 0 }, .{ 22, 1 }, .{ 27, @intFromBool(blend) }, .{ 19, 5 }, .{ 20, 6 }, .{ 28, 0 }, .{ 137, 0 }, .{ 168, 15 }, .{ 174, 0 }, .{ 194, 0 }, .{ 206, 0 } }) |setting| rs(device, setting[0], setting[1]);
    const stage = com.method(*const fn (usize, u32, u32, u32) callconv(.winapi) i32, device, 67);
    _ = stage(device, 0, 1, 2);
    _ = stage(device, 0, 2, 0);
    _ = stage(device, 0, 4, 2);
    _ = stage(device, 0, 5, 0);
    _ = stage(device, 1, 1, 1);
    return true;
}

fn color(rgb: u32, alpha: f32) u32 {
    const a: u32 = @intFromFloat(@max(0, @min(1, alpha)) * 255);
    return (a << 24) | rgb;
}

const Canvas = struct {
    device: usize,
    scale: f32,
    x: f32,
    y: f32,

    fn quad(self: Canvas, r: [4]f32, top: u32, bottom: u32) void {
        const x = self.x + r[0] * self.scale - 0.5;
        const y = self.y + r[1] * self.scale - 0.5;
        const right = x + r[2] * self.scale;
        const base = y + r[3] * self.scale;
        const vertices = [4]Vertex{
            .{ .x = x, .y = y, .color = top },
            .{ .x = right, .y = y, .color = top },
            .{ .x = x, .y = base, .color = bottom },
            .{ .x = right, .y = base, .color = bottom },
        };
        _ = com.method(*const fn (usize, u32, u32, *const [4]Vertex, u32) callconv(.winapi) i32, self.device, 83)(self.device, 5, 2, &vertices, @sizeOf(Vertex));
    }

    fn box(self: Canvas, r: [4]f32, rgb: u32, alpha: f32) void {
        const tint = color(rgb, alpha);
        self.quad(r, tint, tint);
    }

    fn bevel(self: Canvas, r: [4]f32, cut: f32, top: u32, bottom: u32) void {
        const x = self.x + r[0] * self.scale - 0.5;
        const y = self.y + r[1] * self.scale - 0.5;
        const right = x + r[2] * self.scale;
        const base = y + r[3] * self.scale;
        const corner = cut * self.scale;
        const vertices = [6]Vertex{
            .{ .x = x, .y = y, .color = top },
            .{ .x = right - corner, .y = y, .color = top },
            .{ .x = right, .y = y + corner, .color = top },
            .{ .x = right, .y = base, .color = bottom },
            .{ .x = x + corner, .y = base, .color = bottom },
            .{ .x = x, .y = base - corner, .color = bottom },
        };
        _ = com.method(*const fn (usize, u32, u32, *const [6]Vertex, u32) callconv(.winapi) i32, self.device, 83)(self.device, 6, 4, &vertices, @sizeOf(Vertex));
    }

    fn arrow(self: Canvas, x: f32, y: f32, tint: u32) void {
        const left = self.x + x * self.scale - 0.5;
        const center = self.y + y * self.scale - 0.5;
        const size = 9 * self.scale;
        const vertices = [3]Vertex{
            .{ .x = left, .y = center - size / 2, .color = tint },
            .{ .x = left + size, .y = center, .color = tint },
            .{ .x = left, .y = center + size / 2, .color = tint },
        };
        _ = com.method(*const fn (usize, u32, u32, *const [3]Vertex, u32) callconv(.winapi) i32, self.device, 83)(self.device, 4, 1, &vertices, @sizeOf(Vertex));
    }

    fn panel(self: Canvas, rect: [4]f32, shift: f32, alpha: f32) void {
        self.bevel(.{ rect[0] + shift, rect[1], rect[2], rect[3] }, 16, color(0x527281, alpha), color(0x142a36, alpha));
        self.bevel(.{ rect[0] + shift + 2, rect[1] + 2, rect[2] - 4, rect[3] - 4 }, 15, color(0x172a36, alpha * 0.97), color(0x0a141f, alpha * 0.96));
    }

    fn control(self: Canvas, state: State, id: i32, pane: u32, weight: f32) void {
        var r = layout.controlBounds(id, pane, state.keypad != null);
        const fixed = id == 6 or id == 7 or id == 11;
        if (!fixed) r[0] += layout.contentShift(pane, state.view, weight);
        const down = state.pressed == id and state.hovered == id;
        if (down) r[1] += 2;
        const emphasized = id == 1 or id == 2 or (id >= 3 and id <= 5 and state.camera == id - 4) or (id == 10 and state.sound_enabled);
        const selected_key = id >= layout.keypad_first and state.focused == id;
        const active = state.focused == id or state.hovered == id;
        const edge: u32 = if (id == 0 and state.address_invalid) 0xf5787e else if (active) 0xf1c783 else if (emphasized) 0x72a9b5 else 0x49616e;
        const top: u32 = if (id == 0 or down) 0x101b28 else if (active) 0x324b59 else if (emphasized) 0x254654 else 0x253842;
        const bottom: u32 = if (id == 0) 0x162330 else if (active or emphasized) 0x122831 else 0x111d27;
        const alpha = state.opening * weight;
        const card = pane == 0 and (id == 1 or id == 2);
        const cut: f32 = if (card) 14 else if (id == 0) 8 else 7;
        if (active and !down) {
            self.bevel(.{ r[0] - 2, r[1] - 2, r[2] + 4, r[3] + 4 }, cut + 1, color(edge, alpha * 0.24), color(edge, alpha * 0.06));
        }
        self.bevel(r, cut, color(edge, alpha * 0.84), color(0x1a303c, alpha));
        self.bevel(.{ r[0] + 2, r[1] + 2, r[2] - 4, r[3] - 5 }, cut - 1, color(top, alpha), color(bottom, alpha));
        self.box(.{ r[0] + 6, r[1] + 4, r[2] - cut - 12, 1 }, if (id == 0) 0x060b0e else edge, alpha * 0.39);
        if (emphasized or active) {
            self.box(.{ r[0] + 2, r[1] + 7, 3, r[3] - cut - 13 }, edge, alpha);
            if (card or selected_key) self.box(.{ r[0] + cut + 5, r[1] + r[3] - 3, if (card) 44 else 18, 2 }, edge, alpha);
        }
        if (card) {
            const center = r[1] + r[3] / 2;
            const tip = r[0] + r[2] - 30;
            self.bevel(.{ tip - 22, center - 14, 36, 28 }, 6, color(0x0c1922, alpha), color(0x071017, alpha));
            self.box(.{ tip - 12, center - 0.9, 12, 1.8 }, edge, alpha);
            self.arrow(tip, center, color(edge, alpha));
        }
    }
};

pub fn draw(device: usize, width: u32, height: u32, scale: f32, x: f32, y: f32, state: State) void {
    var block: usize = 0;
    if (com.method(*const fn (usize, u32, *usize) callconv(.winapi) i32, device, 59)(device, 1, &block) < 0 or block == 0) return;
    defer com.release(block);
    defer _ = com.method(*const fn (usize) callconv(.winapi) i32, block, 5)(block);
    if (!configure(device, true)) return;
    const c = Canvas{ .device = device, .scale = scale, .x = x, .y = y };
    const a = state.opening;
    c.box(.{ -x / scale, -y / scale, @as(f32, @floatFromInt(width)) / scale, @as(f32, @floatFromInt(height)) / scale }, 0x05080d, a * 0.78);
    c.box(.{ 148, 94, 984, 552 }, 0x426171, a);
    c.quad(.{ 150, 96, 980, 548 }, color(0x152330, a), color(0x090f1b, a));
    const orbits = [_]signal.Orbit{
        .{ .center = .{ 0.734, 0.46 }, .radius = 0.236, .light = 1 },
        .{ .center = .{ 0.752, 0.41 }, .radius = 0.24, .light = if (state.keypad == null) 0.89 else 0.52 },
        .{ .center = .{ 0.742, 0.45 }, .radius = 0.216, .light = 0.94 },
        .{ .center = .{ 0.214, 0.47 }, .radius = 0.175, .light = 0.8 },
    };
    const orbit = orbits[state.view];
    signal.draw(device, .{ x + 150 * scale - 0.5, y + 96 * scale - 0.5, 980 * scale, 548 * scale }, state.time, a, orbit);
    c.quad(.{ 150, 96, 980, 82 }, color(0x090f1b, a * 0.92), color(0x0a1320, a * 0.73));
    c.quad(.{ 150, 508, 980, 136 }, color(0x09131f, a * 0.78), color(0x080d15, a * 0.96));
    c.box(.{ 150, 94, 184, 2 }, 0xe6bb78, a);
    c.box(.{ 1006, 644, 124, 2 }, 0x79b8c7, a);
    for ([_]f32{ 178, 508, 582 }) |line| c.box(.{ 166, line, 948, 1 }, 0x537180, a * 0.8);
    if (state.gamepad) {
        const keypad = state.keypad != null;
        const palette = if (keypad) [4]u32{ 0x586983, 0x20764f, 0x245e91, 0x98454e } else [4]u32{ 0x586983, 0x20764f, 0x98454e, 0 };
        for (0..@as(usize, if (keypad) 4 else 3)) |index| {
            const r = layout.padHintIcon(index, keypad);
            const px: f32 = @floatFromInt(r[0]);
            const py: f32 = @floatFromInt(r[1]);
            if (index == 0) {
                c.box(.{ px + 8, py + 2, 8, 20 }, palette[index], a);
                c.box(.{ px + 2, py + 8, 20, 8 }, palette[index], a);
            } else {
                c.box(.{ px + 2, py, 20, 24 }, palette[index], a);
                c.box(.{ px, py + 2, 24, 20 }, palette[index], a);
            }
        }
    }
    for ([_]i32{ 6, 7, 11 }) |id| c.control(state, id, 0, 1);
    for (state.weights, 0..) |weight, index| {
        if (weight * a < 0.005) continue;
        const pane: u32 = @intCast(index);
        switch (pane) {
            0 => for ([_]i32{ 1, 2 }) |id| c.control(state, id, pane, weight),
            1 => {
                c.control(state, 0, pane, weight);
                c.control(state, 2, pane, weight);
                c.control(state, 8, pane, weight);
                if (state.keypad) |selected| {
                    c.panel(layout.keypad_panel, layout.contentShift(pane, state.view, weight), a * weight);
                    var keypad_state = state;
                    keypad_state.focused = selected;
                    for (0..layout.keypad_count) |key_index| {
                        c.control(keypad_state, layout.keypad_first + @as(i32, @intCast(key_index)), pane, weight);
                    }
                }
            },
            2 => {
                const status: u32 = if (state.fault) 0xf5787e else if (state.lan == 3) 0x67dcb2 else 0xe9bc67;
                const shift = layout.contentShift(pane, state.view, weight);
                c.panel(layout.session_panel, shift, a * weight);
                c.box(.{ 403 + shift, 268, 54, 2 }, status, weight * a);
                c.control(state, 1, pane, weight);
            },
            3 => {
                const shift = layout.contentShift(pane, state.view, weight);
                c.panel(layout.settings_panel, shift, a * weight);
                c.box(.{ 542 + shift, 355, 488, 1 }, 0x41536e, a * weight);
                for ([_]i32{ 3, 4, 5, 8, 10 }) |id| c.control(state, id, pane, weight);
                if (state.hub) c.control(state, 9, pane, weight);
            },
            else => unreachable,
        }
    }
}
pub export var clonewars_overlay_pointer_debug: [8]u32 = @splat(0);
pub fn drawPointer(device: usize, position: [2]f32, scale: f32) void {
    const PointerVertex = extern struct { x: f32, y: f32, z: f32 = 0, rhw: f32 = 1, color: u32 };
    clonewars_overlay_pointer_debug[1] +%= 1;
    clonewars_overlay_pointer_debug[2] = @bitCast(position[0]);
    clonewars_overlay_pointer_debug[3] = @bitCast(position[1]);
    var block: usize = 0;
    const block_result = com.method(*const fn (usize, u32, *usize) callconv(.winapi) i32, device, 59)(device, 1, &block);
    clonewars_overlay_pointer_debug[4] = @bitCast(block_result);
    if (block_result < 0 or block == 0) return;
    defer com.release(block);
    defer _ = com.method(*const fn (usize) callconv(.winapi) i32, block, 5)(block);
    _ = obj(device, 92, 0);
    _ = obj(device, 107, 0);
    const fvf_result = com.method(*const fn (usize, u32) callconv(.winapi) i32, device, 89)(device, 0x44);
    clonewars_overlay_pointer_debug[5] = @bitCast(fvf_result);
    if (fvf_result < 0) return;
    for ([_][2]u32{ .{ 7, 0 }, .{ 14, 0 }, .{ 15, 0 }, .{ 22, 1 }, .{ 27, 0 }, .{ 28, 0 }, .{ 168, 15 }, .{ 174, 0 } }) |r| rs(device, r[0], r[1]);
    const stage = com.method(*const fn (usize, u32, u32, u32) callconv(.winapi) i32, device, 67);
    _ = stage(device, 0, 1, 2); // Select diffuse vertex color.
    _ = stage(device, 0, 2, 0);
    _ = stage(device, 1, 1, 1);
    const outline = [_][2]f32{ .{ 0, 0 }, .{ 0, 25 }, .{ 7, 18 }, .{ 18, 18 } };
    const fill = [_][2]f32{ .{ 2, 5 }, .{ 2, 20 }, .{ 6, 16 }, .{ 13, 16 } };
    const size = @max(0.75, scale);
    const draw_strip = com.method(*const fn (usize, u32, u32, *const [4]PointerVertex, u32) callconv(.winapi) i32, device, 83);
    for ([_][4][2]f32{ outline, fill }, [_]u32{ 0xff0a1420, 0xfffff4d4 }, 0..) |points, tint, i| {
        var vertices: [4]PointerVertex = undefined;
        for (&vertices, points) |*vertex, point| vertex.* = .{
            .x = position[0] + point[0] * size - 0.5,
            .y = position[1] + point[1] * size - 0.5,
            .color = tint,
        };
        clonewars_overlay_pointer_debug[6 + i] = @bitCast(draw_strip(device, 5, 2, &vertices, @sizeOf(PointerVertex)));
    }
}
