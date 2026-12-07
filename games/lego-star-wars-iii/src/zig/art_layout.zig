pub const bounds = [_][4]i32{
    .{ 214, 316, 382, 61 },
    .{ 208, 448, 384, 56 },
    .{ 688, 448, 384, 56 },
    .{ 658, 295, 116, 48 },
    .{ 786, 295, 116, 48 },
    .{ 914, 295, 116, 48 },
    .{ 1060, 112, 54, 50 },
    .{ 166, 522, 146, 46 },
    .{ 814, 522, 144, 46 },
    .{ 544, 446, 486, 48 },
    .{ 658, 371, 116, 48 },
    .{ 970, 522, 144, 46 },
};
pub const keypad_title = [4]i32{ 196, 210, 376, 50 };
pub const keypad_host_ip = [4]i32{ 196, 279, 376, 36 };
pub const keypad_error = [4]i32{ 196, 381, 376, 28 };
pub const join_title = [4]i32{ 214, 219, 382, 56 };
pub const host_ip = [4]i32{ 214, 283, 382, 32 };
pub const error_message = [4]i32{ 214, 382, 382, 32 };
pub const session = [4]i32{ 212, 291, 436, 54 };
pub const host_ping = [4]i32{ 212, 348, 436, 40 };
pub const keypad_first = 12;
pub const keypad_columns = 6;
pub const keypad_count = 12;
pub const settings_title = [4]i32{ 519, 207, 539, 54 };
pub const camera = [4]i32{ 542, 295, 103, 48 };
pub const settings_panel = [4]f32{ 519, 274, 539, 164 };
pub const session_panel = [4]f32{ 204, 234, 452, 252 };
pub const keypad_panel = [4]f32{ 612, 245, 500, 178 };
pub const hints = [4]i32{ 224, 598, 832, 28 };
pub const pad_hint_widths = [4]i32{ 124, 104, 110, 92 };

pub fn padHintIcon(index: usize, keypad: bool) [4]i32 {
    var x: i32 = if (keypad) 425 else 480;
    for (pad_hint_widths[0..index]) |width| x += width;
    return .{ x, 600, 24, 24 };
}

pub const sound = [4]i32{ 542, 371, 103, 48 };

pub fn controlBounds(id: i32, pane: u32, keypad: bool) [4]f32 {
    if (pane == 1 and keypad) {
        if (id == 0) return .{ 196, 318, 376, 58 };
        if (id == 2) return .{ 224, 412, 320, 56 };
    }
    if (id >= keypad_first) {
        const index = id - keypad_first;
        return .{
            @floatFromInt(636 + @mod(index, keypad_columns) * 78),
            @floatFromInt(274 + @divTrunc(index, keypad_columns) * 72),
            66,
            58,
        };
    }
    if (pane == 0) switch (id) {
        1 => return .{ 210, 226, 434, 110 },
        2 => return .{ 210, 358, 434, 110 },
        else => {},
    };
    if (pane == 2 and id == 1) return .{ 248, 413, 364, 54 };
    if (pane == 1 and id == 2) return .{ 214, 418, 382, 56 };
    const r = bounds[@intCast(id)];
    return .{ @floatFromInt(r[0]), @floatFromInt(r[1]), @floatFromInt(r[2]), @floatFromInt(r[3]) };
}

pub fn contentShift(pane: u32, view: u32, weight: f32) f32 {
    return (1 - weight) * (if (pane < view) @as(f32, -22) else 22);
}
