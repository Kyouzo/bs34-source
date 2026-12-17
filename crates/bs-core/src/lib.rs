//! Shared wire formats, configuration and IPC paths for BloodStrike 34.
//!
//! Every packed structure here mirrors a byte layout that `pyexec` and the
//! overlay already speak. Field order is part of the ABI: do not reorder.

use std::fmt;
use std::fs;
use std::io;
use std::path::{Path, PathBuf};

use bytemuck::{Pod, Zeroable};

pub mod sigscan;

pub const CFG_MAGIC: u32 = 0x4253_4346; // "BSCF"
pub const STATE_MAGIC: u32 = 0x4253_5331; // "BSS1"
pub const CATALOG_MAGIC: u32 = 0x4253_4354; // "BSCT"
pub const SKIN_INVENTORY_MAGIC: u32 = 0x4253_4956; // "BSIV"
pub const VERSION: u32 = 7;

pub const CFG_UI_TAG: u32 = 0x5549_0001;
pub const ESP_LINE_ORIGIN_MASK: u32 = 3;
pub const ESP_OFFSCREEN_ARROW: u32 = 1 << 2;

pub const UDP_STATE_PORT: u16 = 47200;
pub const MAX_ENTITIES: usize = 128;
pub const MAX_SKIN_INVENTORY: usize = 4096;

pub const VK_LBUTTON: i32 = 0x01;
pub const VK_RBUTTON: i32 = 0x02;
pub const VK_MBUTTON: i32 = 0x04;
pub const VK_XBUTTON1: i32 = 0x05;
pub const VK_XBUTTON2: i32 = 0x06;
pub const VK_INSERT: i32 = 0x2D;

pub mod flags {
    macro_rules! flag_bits {
        ($($name:ident = $bit:expr),* $(,)?) => {
            $(pub const $name: u32 = 1 << $bit;)*
            pub const ALL: &[u32] = &[$($name),*];
        };
    }

    flag_bits! {
        MENU_OPEN = 0,
        ESP = 1,
        ESP_BOX = 2,
        ESP_SKELETON = 3,
        ESP_LINE = 4,
        ESP_NAME = 5,
        ESP_GUN = 6,
        ESP_DISTANCE = 7,
        ESP_HEALTH = 8,
        ESP_HEADDOT = 9,
        ESP_TEAM = 10,
        ESP_VISIBLE = 11,
        ESP_COUNT = 12,
        AIM = 13,
        AIM_VISIBLE = 14,
        AIM_TEAM = 15,
        AIM_FOV_CIRCLE = 16,
        AIM_HUMANIZE = 17,
        AIM_PREDICT = 18,
        ESP_ARMOR = 19,
        UNLOCK_EFFECTS = 20,
        BLOCK_REPORT = 21,
        SKIN_CURRENT = 22,
        RECOIL = 23,
        AIM_MULTIPOINT = 24,
        FORCE_KILLFX = 25,
        EXIT_CHEAT = 26,
        ESP_CORNER = 27,
        ESP_OUTLINE = 28,
        ESP_GRADIENT = 29,
        ESP_SHADOW = 30,
        ESP_FILLED = 31,
    }
}

pub mod opt {
    pub const AIM_TOGGLE: u32 = 1 << 0;
    pub const AIM_IGNORE_KNOCKED: u32 = 1 << 1;
    pub const AIM_BONES_SET: u32 = 1 << 2;
    pub const ESP_RADAR: u32 = 1 << 3;
    pub const FOV_COLOR_SET: u32 = 1 << 4;
    pub const AIM_SILENT: u32 = 1 << 5;
    pub const AIM_SILENT_V2: u32 = 1 << 6;
    pub const AIM_HEAD: u32 = 1 << 8;
    pub const AIM_NECK: u32 = 1 << 9;
    pub const AIM_BODY: u32 = 1 << 10;
    pub const AIM_BONE_MASK: u32 = AIM_HEAD | AIM_NECK | AIM_BODY;
}

// Per-mode silent-aim settings packed into reserved bits 16..31, pad[1] bits
// 3..18 and pad[2] bits 1..16. Mirrors src/common/bs_cfg.hpp.
pub const MODE_VIS_SHIFT_V1: u32 = 16;
pub const MODE_VIS_SHIFT_V2: u32 = 18;
pub const MODE_VIS_MASK: u32 = 3;
pub const MODE_BONE_SHIFT_V1: u32 = 20;
pub const MODE_BONE_SHIFT_V2: u32 = 23;
pub const MODE_BONE_MASK: u32 = 7;
pub const MODE_PRIO_SHIFT_V1: u32 = 26;
pub const MODE_PRIO_SHIFT_V2: u32 = 29;
pub const MODE_PRIO_MASK: u32 = 7;
pub const MODE_PACKED_MASK: u32 = 0xFFFF_0000;

const _: () = assert!(
    ((MODE_VIS_MASK << MODE_VIS_SHIFT_V1)
        | (MODE_VIS_MASK << MODE_VIS_SHIFT_V2)
        | (MODE_BONE_MASK << MODE_BONE_SHIFT_V1)
        | (MODE_BONE_MASK << MODE_BONE_SHIFT_V2)
        | (MODE_PRIO_MASK << MODE_PRIO_SHIFT_V1)
        | (MODE_PRIO_MASK << MODE_PRIO_SHIFT_V2))
        == MODE_PACKED_MASK
);

pub const PAD1_THEME_MASK: u32 = 0x7;
pub const PAD1_FOV_V1_SHIFT: u32 = 3;
pub const PAD1_FOV_V2_SHIFT: u32 = 11;
pub const PAD_FOV_MASK: u32 = 0xFF;
pub const PAD2_MOTION_BIT: u32 = 1;
pub const PAD2_HIT_V1_SHIFT: u32 = 1;
pub const PAD2_HIT_V2_SHIFT: u32 = 9;
pub const PAD_HIT_MASK: u32 = 0xFF;

fn mode_shift(shift_v1: u32, shift_v2: u32, mode: i32) -> u32 {
    if mode == 2 {
        shift_v2
    } else {
        shift_v1
    }
}
pub fn mode_vis_code(reserved: u32, mode: i32) -> u32 {
    (reserved >> mode_shift(MODE_VIS_SHIFT_V1, MODE_VIS_SHIFT_V2, mode)) & MODE_VIS_MASK
}
pub fn with_mode_vis(reserved: u32, mode: i32, code: u32) -> u32 {
    let shift = mode_shift(MODE_VIS_SHIFT_V1, MODE_VIS_SHIFT_V2, mode);
    (reserved & !(MODE_VIS_MASK << shift)) | ((code & MODE_VIS_MASK) << shift)
}
pub fn mode_bone_code(reserved: u32, mode: i32) -> u32 {
    (reserved >> mode_shift(MODE_BONE_SHIFT_V1, MODE_BONE_SHIFT_V2, mode)) & MODE_BONE_MASK
}
pub fn with_mode_bone(reserved: u32, mode: i32, code: u32) -> u32 {
    let shift = mode_shift(MODE_BONE_SHIFT_V1, MODE_BONE_SHIFT_V2, mode);
    (reserved & !(MODE_BONE_MASK << shift)) | ((code & MODE_BONE_MASK) << shift)
}
pub fn mode_priority_code(reserved: u32, mode: i32) -> u32 {
    (reserved >> mode_shift(MODE_PRIO_SHIFT_V1, MODE_PRIO_SHIFT_V2, mode)) & MODE_PRIO_MASK
}
pub fn with_mode_priority(reserved: u32, mode: i32, code: u32) -> u32 {
    let shift = mode_shift(MODE_PRIO_SHIFT_V1, MODE_PRIO_SHIFT_V2, mode);
    (reserved & !(MODE_PRIO_MASK << shift)) | ((code & MODE_PRIO_MASK) << shift)
}
pub fn pad1_theme(pad1: u32) -> u32 {
    pad1 & PAD1_THEME_MASK
}
pub fn with_pad1_theme(pad1: u32, theme: u32) -> u32 {
    (pad1 & !PAD1_THEME_MASK) | (theme & PAD1_THEME_MASK)
}
pub fn pad1_fov_byte(pad1: u32, mode: i32) -> u32 {
    (pad1 >> mode_shift(PAD1_FOV_V1_SHIFT, PAD1_FOV_V2_SHIFT, mode)) & PAD_FOV_MASK
}
pub fn with_pad1_fov_byte(pad1: u32, mode: i32, byte: u32) -> u32 {
    let shift = mode_shift(PAD1_FOV_V1_SHIFT, PAD1_FOV_V2_SHIFT, mode);
    (pad1 & !(PAD_FOV_MASK << shift)) | ((byte & PAD_FOV_MASK) << shift)
}
pub fn pad2_motion(pad2: u32) -> bool {
    (pad2 & PAD2_MOTION_BIT) != 0
}
pub fn with_pad2_motion(pad2: u32, motion: bool) -> u32 {
    if motion {
        pad2 | PAD2_MOTION_BIT
    } else {
        pad2 & !PAD2_MOTION_BIT
    }
}
pub fn pad2_hit_byte(pad2: u32, mode: i32) -> u32 {
    (pad2 >> mode_shift(PAD2_HIT_V1_SHIFT, PAD2_HIT_V2_SHIFT, mode)) & PAD_HIT_MASK
}
pub fn with_pad2_hit_byte(pad2: u32, mode: i32, byte: u32) -> u32 {
    let shift = mode_shift(PAD2_HIT_V1_SHIFT, PAD2_HIT_V2_SHIFT, mode);
    (pad2 & !(PAD_HIT_MASK << shift)) | ((byte & PAD_HIT_MASK) << shift)
}
pub fn encode_fov_override_byte(fov: f32) -> u32 {
    if !(fov > 0.0) || !fov.is_finite() {
        return 0;
    }
    let clamped = fov.clamp(1.0, 40.0);
    ((clamped * 4.0).round() as u32) & PAD_FOV_MASK
}
pub fn decode_fov_override_byte(byte: u32) -> f32 {
    byte.clamp(4, 160) as f32 / 4.0
}
pub fn sanitize_fov_byte(byte: u32) -> u32 {
    if byte == 0 || byte >= 4 {
        byte.min(160)
    } else {
        0
    }
}
pub fn sanitize_hit_byte(byte: u32) -> u32 {
    byte.min(100)
}

const fn rgba(r: u32, g: u32, b: u32, a: u32) -> u32 {
    r | (g << 8) | (b << 16) | (a << 24)
}

pub const COL_BOX_DEFAULT: u32 = rgba(96, 235, 155, 240);
pub const COL_BOX_HIDDEN_DEFAULT: u32 = rgba(240, 90, 90, 235);
pub const COL_TEAM_DEFAULT: u32 = rgba(90, 170, 255, 220);
pub const COL_MONSTER_DEFAULT: u32 = rgba(255, 200, 80, 235);
pub const COL_SKEL_DEFAULT: u32 = rgba(96, 235, 155, 235);
pub const COL_LINE_DEFAULT: u32 = rgba(89, 113, 162, 190);
pub const COL_NAME_DEFAULT: u32 = rgba(236, 237, 241, 255);
pub const COL_GUN_DEFAULT: u32 = rgba(214, 216, 222, 235);
pub const COL_DIST_DEFAULT: u32 = rgba(200, 205, 215, 240);
pub const COL_HEALTH_DEFAULT: u32 = rgba(96, 235, 155, 240);
pub const COL_ARMOR_DEFAULT: u32 = rgba(80, 180, 255, 240);
pub const COL_HEADDOT_DEFAULT: u32 = rgba(255, 255, 255, 235);
pub const COL_COUNT_DEFAULT: u32 = rgba(96, 235, 155, 255);
pub const COL_FOV_DEFAULT: u32 = rgba(89, 162, 255, 180);

/// Persistent menu/aim/ESP preferences. Serialized size: 160 bytes.
#[repr(C, packed)]
#[derive(Clone, Copy, Pod, Zeroable)]
pub struct Cfg {
    pub magic: u32,
    pub version: u32,
    pub seq: u32,
    pub flags: u32,
    pub apply_seq: u32,
    pub apply_type: i32,
    pub apply_item: u32,
    pub aim_key: i32,
    pub col_fov: u32,
    pub menu_key: i32,
    pub aim_fov: f32,
    pub aim_smooth: f32,
    pub aim_max_dist: f32,
    pub human_smooth: f32,
    pub humanize: f32,
    pub aim_bone: i32,
    pub esp_max_dist: i32,
    pub reserved: u32,
    pub col_box: u32,
    pub col_box_hidden: u32,
    pub col_team: u32,
    pub col_monster: u32,
    pub col_skel: u32,
    pub col_line: u32,
    pub col_name: u32,
    pub col_gun: u32,
    pub col_dist: u32,
    pub col_health: u32,
    pub col_headdot: u32,
    pub col_count: u32,
    pub esp_style: u32,
    pub box_thickness: f32,
    pub skin_hero_item: u32,
    pub skin_gun_item: u32,
    pub skin_knife_item: u32,
    pub auto_skin: u32,
    pub col_armor: u32,
    pub pad: [u32; 3],
}

const _: () = assert!(std::mem::size_of::<Cfg>() == 160);

impl Cfg {
    pub const SIZE: usize = 160;

    pub fn defaults() -> Self {
        let mut cfg = Self::zeroed();
        cfg.magic = CFG_MAGIC;
        cfg.version = VERSION;
        cfg.flags = flags::MENU_OPEN
            | flags::ESP
            | flags::ESP_BOX
            | flags::ESP_SKELETON
            | flags::ESP_NAME
            | flags::ESP_DISTANCE
            | flags::ESP_HEALTH
            | flags::ESP_ARMOR
            | flags::ESP_HEADDOT
            | flags::AIM_FOV_CIRCLE
            | flags::AIM_PREDICT
            | flags::UNLOCK_EFFECTS
            | flags::BLOCK_REPORT
            | flags::RECOIL
            | flags::ESP_COUNT
            | flags::ESP_OUTLINE
            | flags::ESP_GRADIENT
            | flags::ESP_SHADOW;
        cfg.aim_key = VK_RBUTTON;
        cfg.col_fov = COL_FOV_DEFAULT;
        cfg.menu_key = VK_INSERT;
        cfg.aim_fov = 8.0;
        cfg.aim_smooth = 0.35;
        cfg.aim_max_dist = 400.0;
        cfg.human_smooth = 0.5;
        cfg.pad[0] = CFG_UI_TAG;
        cfg.pad[1] = 2;
        cfg.humanize = 0.0;
        cfg.aim_bone = 0;
        cfg.reserved = opt::AIM_BONES_SET | opt::AIM_HEAD | opt::FOV_COLOR_SET;
        cfg.esp_max_dist = 400;
        cfg.col_box = COL_BOX_DEFAULT;
        cfg.col_box_hidden = COL_BOX_HIDDEN_DEFAULT;
        cfg.col_team = COL_TEAM_DEFAULT;
        cfg.col_monster = COL_MONSTER_DEFAULT;
        cfg.col_skel = COL_SKEL_DEFAULT;
        cfg.col_line = COL_LINE_DEFAULT;
        cfg.col_name = COL_NAME_DEFAULT;
        cfg.col_gun = COL_GUN_DEFAULT;
        cfg.col_dist = COL_DIST_DEFAULT;
        cfg.col_health = COL_HEALTH_DEFAULT;
        cfg.col_armor = COL_ARMOR_DEFAULT;
        cfg.col_headdot = COL_HEADDOT_DEFAULT;
        cfg.col_count = COL_COUNT_DEFAULT;
        cfg.esp_style = 0;
        cfg.box_thickness = 1.5;
        cfg.skin_hero_item = 0;
        cfg.skin_gun_item = 0;
        cfg.skin_knife_item = 0;
        cfg.auto_skin = 1;
        cfg
    }

    pub fn has(&self, flag: u32) -> bool {
        self.flags & flag != 0
    }

    pub fn has_opt(&self, opt: u32) -> bool {
        self.reserved & opt != 0
    }

    pub fn set_flag(&mut self, flag: u32, on: bool) -> bool {
        let before = self.flags;
        self.flags = if on { before | flag } else { before & !flag };
        self.flags != before
    }

    pub fn set_opt(&mut self, option: u32, on: bool) -> bool {
        let before = self.reserved;
        self.reserved = if on {
            before | option
        } else {
            before & !option
        };
        self.reserved != before
    }

    /// Repairs values that cannot be trusted from disk. Mirrors `LoadCfg`.
    pub fn sanitize(&mut self) {
        if !finite_in(self.aim_fov, 1.0, 180.0) {
            self.aim_fov = 8.0;
        }
        if !finite_in(self.aim_smooth, 0.01, 1.0) {
            self.aim_smooth = 0.35;
        }
        if !finite_in(self.aim_max_dist, 10.0, 2000.0) {
            self.aim_max_dist = 400.0;
        }
        if !finite_in(self.humanize, 0.0, 2.0) {
            self.humanize = 0.0;
        }
        if self.esp_max_dist < 10 || self.esp_max_dist > 2000 {
            self.esp_max_dist = 400;
        }
        if !finite_in(self.box_thickness, 0.5, 5.0) {
            self.box_thickness = 1.5;
        }
        // `Cfg` is `packed`, so these must be read and written by value;
        // taking `&mut self.field` would be an unaligned reference.
        macro_rules! fix_color {
            ($($field:ident => $fallback:expr),* $(,)?) => {
                $(
                    if self.$field == 0 {
                        self.$field = $fallback;
                    }
                )*
            };
        }
        fix_color! {
            col_box => COL_BOX_DEFAULT,
            col_box_hidden => COL_BOX_HIDDEN_DEFAULT,
            col_team => COL_TEAM_DEFAULT,
            col_monster => COL_MONSTER_DEFAULT,
            col_skel => COL_SKEL_DEFAULT,
            col_line => COL_LINE_DEFAULT,
            col_name => COL_NAME_DEFAULT,
            col_gun => COL_GUN_DEFAULT,
            col_dist => COL_DIST_DEFAULT,
            col_health => COL_HEALTH_DEFAULT,
            col_armor => COL_ARMOR_DEFAULT,
            col_headdot => COL_HEADDOT_DEFAULT,
            col_count => COL_COUNT_DEFAULT,
        }
        if self.aim_bone < 0 || self.aim_bone > 4 {
            self.aim_bone = 0;
        }
        if self.aim_key < 0 || self.aim_key > 255 {
            self.aim_key = VK_RBUTTON;
        }
        if self.menu_key < 0 || self.menu_key > 255 {
            self.menu_key = VK_INSERT;
        }
        if self.reserved & opt::AIM_BONES_SET == 0 {
            let bones = if self.flags & flags::AIM_MULTIPOINT != 0 || self.aim_bone == 4 {
                opt::AIM_BONE_MASK
            } else if self.aim_bone == 0 {
                opt::AIM_HEAD
            } else if self.aim_bone == 1 {
                opt::AIM_NECK
            } else {
                opt::AIM_BODY
            };
            self.reserved = (self.reserved & !opt::AIM_BONE_MASK) | opt::AIM_BONES_SET | bones;
        }
        if self.reserved & opt::AIM_BONE_MASK == 0 {
            self.reserved |= opt::AIM_HEAD;
        }
        if self.reserved & opt::FOV_COLOR_SET == 0 {
            self.col_fov = COL_FOV_DEFAULT;
            self.reserved |= opt::FOV_COLOR_SET;
        }
        self.flags &= !flags::AIM_MULTIPOINT;
        if !finite_in(self.human_smooth, 0.01, 1.0) {
            self.human_smooth = 0.5;
        }
        if self.pad[0] != CFG_UI_TAG {
            self.pad[0] = CFG_UI_TAG;
            self.pad[1] = 2;
            self.pad[2] = 0;
        } else {
            let mut pad1 = self.pad[1];
            if pad1_theme(pad1) > 4 {
                pad1 = with_pad1_theme(pad1, 2);
            }
            for mode in 1..=2 {
                let byte = sanitize_fov_byte(pad1_fov_byte(pad1, mode));
                pad1 = with_pad1_fov_byte(pad1, mode, byte);
            }
            self.pad[1] = pad1;

            let mut pad2 = self.pad[2];
            pad2 = with_pad2_motion(pad2, pad2_motion(pad2));
            for mode in 1..=2 {
                let byte = sanitize_hit_byte(pad2_hit_byte(pad2, mode));
                pad2 = with_pad2_hit_byte(pad2, mode, byte);
            }
            self.pad[2] = pad2;
        }
        // Session commands must never be replayed when loading preferences.
        self.flags = (self.flags & !flags::EXIT_CHEAT) | flags::MENU_OPEN;
        self.apply_seq = 0;
        self.apply_item = 0;
        self.apply_type = 0;
    }

    pub fn from_bytes(bytes: &[u8]) -> Option<Self> {
        bytemuck::try_from_bytes(bytes).ok().copied()
    }

    pub fn to_bytes(&self) -> [u8; Self::SIZE] {
        let mut out = [0u8; Self::SIZE];
        out.copy_from_slice(bytemuck::bytes_of(self));
        out
    }
}

impl Default for Cfg {
    fn default() -> Self {
        Self::defaults()
    }
}

impl fmt::Debug for Cfg {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let magic = self.magic;
        let version = self.version;
        let seq = self.seq;
        let flags = self.flags;
        let reserved = self.reserved;
        let menu_key = self.menu_key;
        let aim_key = self.aim_key;
        let aim_fov = self.aim_fov;
        let aim_smooth = self.aim_smooth;
        let aim_max_dist = self.aim_max_dist;
        let esp_max_dist = self.esp_max_dist;
        let box_thickness = self.box_thickness;
        let human_smooth = self.human_smooth;
        let humanize = self.humanize;
        let aim_bone = self.aim_bone;
        f.debug_struct("Cfg")
            .field("magic", &magic)
            .field("version", &version)
            .field("seq", &seq)
            .field("flags", &format_args!("{flags:#010x}"))
            .field("reserved", &format_args!("{reserved:#010x}"))
            .field("menu_key", &menu_key)
            .field("aim_key", &aim_key)
            .field("aim_fov", &aim_fov)
            .field("aim_smooth", &aim_smooth)
            .field("aim_max_dist", &aim_max_dist)
            .field("esp_max_dist", &esp_max_dist)
            .field("box_thickness", &box_thickness)
            .field("human_smooth", &human_smooth)
            .field("humanize", &humanize)
            .field("aim_bone", &aim_bone)
            .finish()
    }
}

fn finite_in(value: f32, lo: f32, hi: f32) -> bool {
    value.is_finite() && (lo..=hi).contains(&value)
}

/// One entity record streamed by `pyexec`. Serialized size: 280 bytes.
#[repr(C, packed)]
#[derive(Clone, Copy)]
pub struct Ent {
    pub id: u64,
    pub name: [u8; 40],
    pub gun: [u8; 32],
    pub head: [f32; 3],
    pub feet: [f32; 3],
    pub head_screen: [f32; 2],
    pub feet_screen: [f32; 2],
    pub distance: f32,
    pub hp: f32,
    pub max_hp: f32,
    pub armor: f32,
    pub max_armor: f32,
    pub team: i32,
    pub visible: u8,
    pub is_team: u8,
    pub is_monster: u8,
    pub alive: u8,
    pub is_knocked: u32,
    pub bones: [[f32; 2]; 16],
}

const _: () = assert!(std::mem::size_of::<Ent>() == 280);

// bytemuck does not implement `Pod` for byte arrays longer than 32; `Ent` is
// `repr(C, packed)` integer/float fields only, so the impls are sound.
unsafe impl Pod for Ent {}
unsafe impl Zeroable for Ent {}

impl Ent {
    pub const SIZE: usize = 280;
    pub const BONE_COUNT: usize = 16;

    pub fn name_str(&self) -> &str {
        cstr(&self.name)
    }

    pub fn gun_str(&self) -> &str {
        cstr(&self.gun)
    }

    pub fn is_visible(&self) -> bool {
        self.visible != 0
    }

    pub fn is_alive(&self) -> bool {
        self.alive != 0
    }

    pub fn from_bytes(bytes: &[u8]) -> Option<Self> {
        bytemuck::try_from_bytes(bytes).ok().copied()
    }
}

/// Screen/match snapshot prefix. Serialized size: 84 bytes.
#[repr(C, packed)]
#[derive(Clone, Copy, Pod, Zeroable)]
pub struct State {
    pub magic: u32,
    pub version: u32,
    pub seq: u32,
    pub count: u32,
    pub tick_ms: u64,
    pub screen_w: f32,
    pub screen_h: f32,
    pub local_pos: [f32; 3],
    pub cam_pos: [f32; 3],
    pub cam_forward: [f32; 3],
    pub yaw: f32,
    pub pitch: f32,
    pub fov: f32,
    pub in_match: u8,
    pub local_valid: u8,
    pub local_hero_id: u16,
}

const _: () = assert!(std::mem::size_of::<State>() == 84);

impl State {
    pub const SIZE: usize = 84;

    pub fn from_bytes(bytes: &[u8]) -> Option<Self> {
        bytemuck::try_from_bytes(bytes).ok().copied()
    }

    pub fn is_live(&self) -> bool {
        self.in_match != 0 && self.local_valid != 0
    }
}

impl fmt::Debug for State {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let magic = self.magic;
        let version = self.version;
        let seq = self.seq;
        let count = self.count;
        let tick_ms = self.tick_ms;
        let screen = (self.screen_w, self.screen_h);
        let in_match = self.in_match;
        let local_valid = self.local_valid;
        let local_hero_id = self.local_hero_id;
        f.debug_struct("State")
            .field("magic", &format_args!("{magic:#010x}"))
            .field("version", &version)
            .field("seq", &seq)
            .field("count", &count)
            .field("tick_ms", &tick_ms)
            .field("screen", &screen)
            .field("in_match", &in_match)
            .field("local_valid", &local_valid)
            .field("local_hero_id", &local_hero_id)
            .finish()
    }
}

/// Catalog header. Serialized size: 16 bytes.
#[repr(C, packed)]
#[derive(Clone, Copy, Pod, Zeroable)]
pub struct CatHead {
    pub magic: u32,
    pub version: u32,
    pub hero_count: u32,
    pub gun_count: u32,
}

const _: () = assert!(std::mem::size_of::<CatHead>() == 16);

/// Catalog/inventory record. Serialized size: 64 bytes.
#[repr(C, packed)]
#[derive(Clone, Copy)]
pub struct CatEntry {
    pub a: u32,
    pub b: u32,
    pub c: u32,
    pub d: u32,
    pub name: [u8; 48],
}

const _: () = assert!(std::mem::size_of::<CatEntry>() == 64);

unsafe impl Pod for CatEntry {}
unsafe impl Zeroable for CatEntry {}

impl CatEntry {
    pub const SIZE: usize = 64;

    pub fn name_str(&self) -> &str {
        cstr(&self.name)
    }

    pub fn from_bytes(bytes: &[u8]) -> Option<Self> {
        bytemuck::try_from_bytes(bytes).ok().copied()
    }
}

fn cstr(bytes: &[u8]) -> &str {
    let end = bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
    std::str::from_utf8(&bytes[..end]).unwrap_or("")
}

/// Where runtime IPC files live. `root` is the directory holding `ipc\`.
#[derive(Clone, Debug)]
pub struct RuntimePaths {
    pub root: PathBuf,
    pub ipc: PathBuf,
    pub cfg: PathBuf,
    pub saved_cfg: PathBuf,
    pub state: PathBuf,
    pub catalog: PathBuf,
    pub skin_inventory: PathBuf,
    pub overlay_log: PathBuf,
}

impl RuntimePaths {
    pub fn for_root(root: impl Into<PathBuf>) -> Self {
        let root = root.into();
        let ipc = root.join("ipc");
        let saved_cfg = local_app_data()
            .map(|local| {
                let dir = local.join("CiyE").join("BloodStrike");
                let _ = fs::create_dir_all(&dir);
                dir.join("config.bin")
            })
            .unwrap_or_else(|| ipc.join("settings.bin"));
        let skin_inventory = local_app_data()
            .map(|local| {
                local
                    .join("CiyE")
                    .join("BloodStrike")
                    .join("skin_inventory.bin")
            })
            .unwrap_or_else(|| ipc.join("skin_inventory.bin"));
        Self {
            cfg: ipc.join("cfg.bin"),
            state: ipc.join("state.bin"),
            catalog: ipc.join("catalog.bin"),
            overlay_log: root.join("overlay_log.txt"),
            skin_inventory,
            saved_cfg,
            ipc,
            root,
        }
    }

    /// Creates the IPC directory; safe to call repeatedly.
    pub fn ensure_ipc(&self) -> io::Result<()> {
        fs::create_dir_all(&self.ipc)
    }
}

fn local_app_data() -> Option<PathBuf> {
    std::env::var_os("LOCALAPPDATA")
        .filter(|v| !v.is_empty())
        .map(PathBuf::from)
}

/// Resolves the asset root for an injected DLL.
///
/// Order: a sibling `ipc` directory, the loader's root hint, then the old
/// two-levels-up fallback.
pub fn resolve_root(module_dir: &Path) -> PathBuf {
    if module_dir.join("ipc").is_dir() {
        return module_dir.to_path_buf();
    }
    if let Some(hint) = read_root_hint() {
        if hint.join("ipc").is_dir() {
            return hint;
        }
    }
    module_dir.join("..").join("..")
}

/// Reads `%TEMP%\CiyE_BSLoader\root.txt`, written by the loader.
pub fn read_root_hint() -> Option<PathBuf> {
    let path = std::env::temp_dir().join("CiyE_BSLoader").join("root.txt");
    let bytes = fs::read(path).ok()?;
    if bytes.len() < 2 || bytes.len() > 4096 {
        return None;
    }
    let mut units: Vec<u16> = bytes
        .chunks_exact(2)
        .map(|pair| u16::from_le_bytes([pair[0], pair[1]]))
        .collect();
    while units.last() == Some(&0) {
        units.pop();
    }
    if units.is_empty() {
        return None;
    }
    let text = String::from_utf16(&units).ok()?;
    Some(PathBuf::from(text))
}

/// Writes the loader root hint consumed by injected DLLs.
pub fn write_root_hint(root: &Path) -> io::Result<()> {
    let dir = std::env::temp_dir().join("CiyE_BSLoader");
    fs::create_dir_all(&dir)?;
    let mut data = Vec::with_capacity(root.as_os_str().len() * 2 + 2);
    for unit in root.to_string_lossy().encode_utf16() {
        data.extend_from_slice(&unit.to_le_bytes());
    }
    fs::write(dir.join("root.txt"), data)
}

/// Result of reading persistent preferences.
#[derive(Clone, Debug)]
pub struct LoadedConfig {
    pub cfg: Cfg,
    /// True only when a saved file was parsed and accepted.
    pub loaded: bool,
    /// True when the saved file may be replaced.
    pub writable: bool,
    pub error: Option<String>,
}

/// Loads `%LOCALAPPDATA%\CiyE\BloodStrike\config.bin`, falling back to the
/// runtime copy when no saved file exists yet.
pub fn load_config(paths: &RuntimePaths) -> LoadedConfig {
    let missing = match fs::metadata(&paths.saved_cfg) {
        Ok(_) => false,
        Err(err) => err.kind() == io::ErrorKind::NotFound,
    };
    let source = if missing {
        &paths.cfg
    } else {
        &paths.saved_cfg
    };
    let parsed = fs::read(source)
        .ok()
        .and_then(|bytes| Cfg::from_bytes(&bytes));

    let Some(mut cfg) = parsed.filter(|c| c.magic == CFG_MAGIC && c.version == VERSION) else {
        let mut cfg = Cfg::defaults();
        cfg.sanitize();
        return LoadedConfig {
            cfg,
            loaded: false,
            writable: missing,
            error: if missing {
                None
            } else {
                Some("Invalid config. Save to replace.".to_owned())
            },
        };
    };

    cfg.sanitize();
    LoadedConfig {
        cfg,
        loaded: true,
        writable: true,
        error: None,
    }
}

#[derive(Clone, Debug, Default)]
pub struct SaveOutcome {
    /// Runtime copy (`ipc\cfg.bin`) was written.
    pub published: bool,
    /// Saved preferences were written.
    pub saved: bool,
    pub error: Option<String>,
}

/// Publishes the config to the runtime IPC file and to saved preferences.
/// Bumps `seq`; callers mirror it into shared memory themselves.
pub fn save_config(paths: &RuntimePaths, cfg: &mut Cfg, writable: bool) -> SaveOutcome {
    cfg.magic = CFG_MAGIC;
    cfg.version = VERSION;
    cfg.seq = cfg.seq.wrapping_add(1);
    if cfg.seq == 0 {
        cfg.seq = 1;
    }

    let published = paths
        .ensure_ipc()
        .and_then(|()| fs::write(&paths.cfg, cfg.to_bytes()))
        .is_ok();

    if !writable {
        return SaveOutcome {
            published,
            saved: false,
            error: None,
        };
    }

    let mut saved = *cfg;
    saved.flags &= !(flags::MENU_OPEN | flags::EXIT_CHEAT);
    saved.apply_seq = 0;
    saved.apply_item = 0;
    saved.apply_type = 0;

    let saved_ok = fs::write(&paths.saved_cfg, saved.to_bytes()).is_ok();
    if !saved_ok {
        return SaveOutcome {
            published,
            saved: false,
            error: Some("Config save failed. Check permissions.".to_owned()),
        };
    }
    if !published {
        return SaveOutcome {
            published,
            saved: true,
            error: Some("Saved; runtime update pending.".to_owned()),
        };
    }
    SaveOutcome {
        published,
        saved: true,
        error: None,
    }
}

/// One file embedded in the loader image.
#[derive(Clone, Copy)]
pub struct PayloadEntry<'a> {
    pub name: &'a str,
    pub data: &'a [u8],
}

/// Parsed `BSLDPAY1` footer payload.
#[derive(Clone)]
pub struct Payload<'a> {
    pub base: &'a [u8],
    pub entries: Vec<PayloadEntry<'a>>,
    pub size: usize,
}

pub const PAYLOAD_MAGIC: &[u8; 8] = b"BSLDPAY1";

/// Splits a loader image into its original executable and its payload.
pub fn parse_payload(image: &[u8]) -> Option<Payload<'_>> {
    if image.len() < 16 {
        return None;
    }
    let footer = image.len() - 16;
    if &image[footer..footer + 8] != PAYLOAD_MAGIC {
        return None;
    }
    let size = u64::from_le_bytes(image[footer + 8..].try_into().ok()?) as usize;
    if size > footer {
        return None;
    }
    let payload_start = footer - size;
    let payload = &image[payload_start..footer];

    let mut entries = Vec::new();
    let mut cursor = 0usize;
    while cursor < payload.len() {
        let name_len = read_u32(payload, &mut cursor)? as usize;
        let name_end = cursor.checked_add(name_len)?;
        let name = std::str::from_utf8(payload.get(cursor..name_end)?).ok()?;
        cursor = name_end;
        let data_len = read_u64(payload, &mut cursor)? as usize;
        let data_end = cursor.checked_add(data_len)?;
        let data = payload.get(cursor..data_end)?;
        cursor = data_end;
        entries.push(PayloadEntry { name, data });
    }

    Some(Payload {
        base: &image[..payload_start],
        entries,
        size,
    })
}

impl<'a> Payload<'a> {
    pub fn get(&self, name: &str) -> Option<&'a [u8]> {
        self.entries
            .iter()
            .find(|entry| entry.name == name)
            .map(|entry| entry.data)
    }
}

fn read_u32(bytes: &[u8], cursor: &mut usize) -> Option<u32> {
    let end = cursor.checked_add(4)?;
    let value = u32::from_le_bytes(bytes.get(*cursor..end)?.try_into().ok()?);
    *cursor = end;
    Some(value)
}

fn read_u64(bytes: &[u8], cursor: &mut usize) -> Option<u64> {
    let end = cursor.checked_add(8)?;
    let value = u64::from_le_bytes(bytes.get(*cursor..end)?.try_into().ok()?);
    *cursor = end;
    Some(value)
}

/// Appends a payload footer to an executable image.
pub fn build_payload(image: &[u8], entries: &[(&str, &[u8])]) -> Vec<u8> {
    let base = parse_payload(image).map(|p| p.base).unwrap_or(image);
    let mut body = Vec::new();
    for (name, data) in entries {
        body.extend_from_slice(&(name.len() as u32).to_le_bytes());
        body.extend_from_slice(name.as_bytes());
        body.extend_from_slice(&(data.len() as u64).to_le_bytes());
        body.extend_from_slice(data);
    }
    let mut out = Vec::with_capacity(base.len() + body.len() + 16);
    out.extend_from_slice(base);
    out.extend_from_slice(&body);
    out.extend_from_slice(PAYLOAD_MAGIC);
    out.extend_from_slice(&(body.len() as u64).to_le_bytes());
    out
}

/// RVAs into `BloodStrike.exe` for the Python entry points the bridge calls,
/// plus the two `PyThreadState`/frame offsets used to find the live globals
/// dict. The bridge resolves the RVAs by signature scan; this struct carries an
/// explicit `bridge.ini` override (`--py-offsets`) and the last verified
/// build's values. The original C++ hard-coded them, which broke on every game
/// update.
///
/// An RVA of `0` means "resolve by signature scan". The two struct offsets are
/// not RVAs and default to the CPython 3.14 x64 layout.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct PyOffsets {
    pub gil_ensure: usize,
    pub gil_release: usize,
    pub run_simple: usize,
    pub run_string: usize,
    pub tstate_get: usize,
    pub add_module_ref: usize,
    pub module_get_dict: usize,
    pub err_print: usize,
    /// `PyThreadState::current_frame` (typedef `_PyInterpreterFrame *`).
    pub current_frame: usize,
    /// `_PyInterpreterFrame::f_globals`.
    pub frame_globals: usize,
}

impl PyOffsets {
    /// CPython 3.14 x64 `PyThreadState::current_frame`.
    pub const DEFAULT_CURRENT_FRAME: usize = 0x48;
    /// CPython 3.14 x64 `_PyInterpreterFrame::f_globals`.
    pub const DEFAULT_FRAME_GLOBALS: usize = 0x18;

    /// Every RVA unresolved, layout offsets at their defaults. `0` tells the
    /// bridge to scan, so a `bridge.ini` that predates a key never pins it to
    /// an address from another build.
    pub const fn blank() -> Self {
        Self {
            gil_ensure: 0,
            gil_release: 0,
            run_simple: 0,
            run_string: 0,
            tstate_get: 0,
            add_module_ref: 0,
            module_get_dict: 0,
            err_print: 0,
            current_frame: Self::DEFAULT_CURRENT_FRAME,
            frame_globals: Self::DEFAULT_FRAME_GLOBALS,
        }
    }
}

impl Default for PyOffsets {
    fn default() -> Self {
        // Last verified against the 2026-12-10 build, CPython 3.14.0: each
        // signature matched in `.text` (tstate_get hits two identical TLS
        // accessors; the first is used). These are documentation and the
        // `--py-offsets` fallback; the bridge scans first.
        Self {
            gil_ensure: 0x2AD_C1C0,
            gil_release: 0x2AD_C290,
            run_simple: 0x2A9_DEE0,
            run_string: 0x2A9_FDA0,
            tstate_get: 0x2AD_D0E0,
            add_module_ref: 0x2AB_9DA0,
            module_get_dict: 0x2A9_4850,
            err_print: 0x2A9_FAB0,
            current_frame: Self::DEFAULT_CURRENT_FRAME,
            frame_globals: Self::DEFAULT_FRAME_GLOBALS,
        }
    }
}

impl PyOffsets {
    pub const FILE_NAME: &'static str = "bridge.ini";

    /// Parses `key = value` lines. The three original entry points are
    /// required so a stale or truncated file is rejected; every key added later
    /// is optional and falls back to [`Self::default`]. Unknown keys are ignored
    /// so the file can carry comments or future fields.
    pub fn from_text(text: &str) -> Option<Self> {
        let mut offsets = Self::blank();
        let mut seen = 0u8;
        for line in text.lines() {
            let line = line.trim();
            if line.is_empty() || line.starts_with('#') {
                continue;
            }
            let Some((key, value)) = line.split_once('=') else {
                continue;
            };
            let value = parse_offset(value)?;
            match key.trim().to_ascii_lowercase().as_str() {
                "gil_ensure" => {
                    offsets.gil_ensure = value;
                    seen |= 1;
                }
                "gil_release" => {
                    offsets.gil_release = value;
                    seen |= 2;
                }
                "run_simple" => {
                    offsets.run_simple = value;
                    seen |= 4;
                }
                "run_string" => offsets.run_string = value,
                "tstate_get" => offsets.tstate_get = value,
                "add_module_ref" => offsets.add_module_ref = value,
                "module_get_dict" => offsets.module_get_dict = value,
                "err_print" => offsets.err_print = value,
                "current_frame" => offsets.current_frame = value,
                "frame_globals" => offsets.frame_globals = value,
                _ => {}
            }
        }
        (seen == 7).then_some(offsets)
    }

    pub fn to_text(&self) -> String {
        format!(
            "# Python RVAs inside BloodStrike.exe (hex, module-relative; 0 = scan)\n\
             # Trailing keys are offsets into PyThreadState / _PyInterpreterFrame.\n\
             gil_ensure = 0x{:X}\n\
             gil_release = 0x{:X}\n\
             run_simple = 0x{:X}\n\
             run_string = 0x{:X}\n\
             tstate_get = 0x{:X}\n\
             add_module_ref = 0x{:X}\n\
             module_get_dict = 0x{:X}\n\
             err_print = 0x{:X}\n\
             current_frame = 0x{:X}\n\
             frame_globals = 0x{:X}\n",
            self.gil_ensure,
            self.gil_release,
            self.run_simple,
            self.run_string,
            self.tstate_get,
            self.add_module_ref,
            self.module_get_dict,
            self.err_print,
            self.current_frame,
            self.frame_globals
        )
    }
}

fn parse_offset(text: &str) -> Option<usize> {
    let text = text.trim();
    match text.strip_prefix("0x").or_else(|| text.strip_prefix("0X")) {
        Some(hex) => usize::from_str_radix(hex, 16).ok(),
        None => text.parse().ok(),
    }
}

/// Reads `bridge.ini` from the staged payload root. Missing or partial files
/// fall back to [`PyOffsets::default`] at the call site.
pub fn read_bridge_offsets(root: &Path) -> Option<PyOffsets> {
    let text = fs::read_to_string(root.join(PyOffsets::FILE_NAME)).ok()?;
    PyOffsets::from_text(&text)
}

pub fn write_bridge_offsets(root: &Path, offsets: &PyOffsets) -> io::Result<()> {
    fs::write(root.join(PyOffsets::FILE_NAME), offsets.to_text())
}

/// A decoded UDP state packet.
#[derive(Clone)]
pub struct Snapshot {
    pub state: State,
    pub ents: Vec<Ent>,
}

/// Parses the `State + Ent[count]` datagram sent to port 47200.
pub fn parse_state_packet(buf: &[u8]) -> Option<Snapshot> {
    let state = State::from_bytes(buf.get(..State::SIZE)?)?;
    if state.magic != STATE_MAGIC || state.version != VERSION {
        return None;
    }
    let count = (state.count as usize).min(MAX_ENTITIES);
    let needed = State::SIZE.checked_add(count.checked_mul(Ent::SIZE)?)?;
    if buf.len() < needed {
        return None;
    }
    let mut ents = Vec::with_capacity(count);
    let records = &buf[State::SIZE..needed];
    for chunk in records.chunks_exact(Ent::SIZE) {
        ents.push(Ent::from_bytes(chunk).unwrap_or_else(Ent::zeroed));
    }
    Some(Snapshot { state, ents })
}

/// Catalog split into heroes and guns.
#[derive(Clone, Default)]
pub struct Catalog {
    pub heroes: Vec<CatEntry>,
    pub guns: Vec<CatEntry>,
}

impl Catalog {
    pub fn ready(&self) -> bool {
        !self.heroes.is_empty() && self.guns.len() >= 100
    }
}

/// Parses `catalog.bin`.
pub fn parse_catalog(buf: &[u8]) -> Option<Catalog> {
    let head =
        bytemuck::try_from_bytes::<CatHead>(buf.get(..std::mem::size_of::<CatHead>())?).ok()?;
    if head.magic != CATALOG_MAGIC || head.version != VERSION || head.gun_count < 100 {
        return None;
    }
    let hero_count = head.hero_count as usize;
    let gun_count = head.gun_count as usize;
    let needed = std::mem::size_of::<CatHead>()
        .checked_add(hero_count.checked_mul(CatEntry::SIZE)?)?
        .checked_add(gun_count.checked_mul(CatEntry::SIZE)?)?;
    if buf.len() < needed {
        return None;
    }
    let mut offset = std::mem::size_of::<CatHead>();
    let mut heroes = Vec::with_capacity(hero_count);
    for _ in 0..hero_count {
        heroes.push(CatEntry::from_bytes(&buf[offset..offset + CatEntry::SIZE])?);
        offset += CatEntry::SIZE;
    }
    let mut guns = Vec::with_capacity(gun_count);
    for _ in 0..gun_count {
        guns.push(CatEntry::from_bytes(&buf[offset..offset + CatEntry::SIZE])?);
        offset += CatEntry::SIZE;
    }
    Some(Catalog { heroes, guns })
}

pub fn load_catalog(paths: &RuntimePaths) -> Option<Catalog> {
    parse_catalog(&fs::read(&paths.catalog).ok()?)
}

/// Saved skin loadout, validated the same way as the overlay does.
#[derive(Clone, Default)]
pub struct SkinInventory {
    pub entries: Vec<CatEntry>,
}

pub fn load_skin_inventory(paths: &RuntimePaths) -> io::Result<SkinInventory> {
    let bytes = fs::read(&paths.skin_inventory)?;
    if bytes.len() < 12 {
        return Err(io::Error::new(
            io::ErrorKind::InvalidData,
            "inventory too small",
        ));
    }
    let magic = u32::from_le_bytes(bytes[0..4].try_into().expect("4 bytes"));
    let version = u32::from_le_bytes(bytes[4..8].try_into().expect("4 bytes"));
    let count = u32::from_le_bytes(bytes[8..12].try_into().expect("4 bytes")) as usize;
    if magic != SKIN_INVENTORY_MAGIC
        || version != 1
        || count > MAX_SKIN_INVENTORY
        || bytes.len() != 12 + count * CatEntry::SIZE
    {
        return Err(io::Error::new(
            io::ErrorKind::InvalidData,
            "inventory format invalid",
        ));
    }
    let mut entries = Vec::with_capacity(count);
    for chunk in bytes[12..].chunks_exact(CatEntry::SIZE) {
        let entry = CatEntry::from_bytes(chunk)
            .ok_or_else(|| io::Error::new(io::ErrorKind::InvalidData, "inventory entry"))?;
        entries.push(entry);
    }
    Ok(SkinInventory { entries })
}

pub fn save_skin_inventory(paths: &RuntimePaths, entries: &[CatEntry]) -> io::Result<()> {
    if entries.len() > MAX_SKIN_INVENTORY {
        return Err(io::Error::new(
            io::ErrorKind::InvalidInput,
            "inventory full",
        ));
    }
    if let Some(dir) = paths.skin_inventory.parent() {
        fs::create_dir_all(dir)?;
    }
    let mut bytes = Vec::with_capacity(12 + entries.len() * CatEntry::SIZE);
    bytes.extend_from_slice(&SKIN_INVENTORY_MAGIC.to_le_bytes());
    bytes.extend_from_slice(&1u32.to_le_bytes());
    bytes.extend_from_slice(&(entries.len() as u32).to_le_bytes());
    for entry in entries {
        bytes.extend_from_slice(bytemuck::bytes_of(entry));
    }
    fs::write(&paths.skin_inventory, bytes)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn layouts_match_the_wire() {
        assert_eq!(std::mem::size_of::<Cfg>(), 160);
        assert_eq!(std::mem::size_of::<Ent>(), 280);
        assert_eq!(std::mem::size_of::<State>(), 84);
        assert_eq!(std::mem::size_of::<CatHead>(), 16);
        assert_eq!(std::mem::size_of::<CatEntry>(), 64);
    }

    #[test]
    fn defaults_are_sane() {
        let cfg = Cfg::defaults();
        let magic = cfg.magic;
        assert_eq!(magic, CFG_MAGIC);
        let version = cfg.version;
        assert_eq!(version, VERSION);
        let menu_key = cfg.menu_key;
        assert_eq!(menu_key, VK_INSERT);
        let aim_bone = cfg.aim_bone;
        assert_eq!(aim_bone, 0);
        assert!(cfg.has(flags::ESP));
        assert!(!cfg.has(flags::AIM));
        assert!(cfg.has_opt(opt::AIM_HEAD));
        let pad0 = cfg.pad[0];
        assert_eq!(pad0, CFG_UI_TAG);
    }

    #[test]
    fn sanitize_repairs_bad_values() {
        let mut cfg = Cfg::zeroed();
        cfg.magic = CFG_MAGIC;
        cfg.version = VERSION;
        cfg.aim_fov = f32::NAN;
        cfg.aim_smooth = 9.0;
        cfg.aim_max_dist = -1.0;
        cfg.esp_max_dist = 9999;
        cfg.menu_key = -4;
        cfg.aim_key = 999;
        cfg.box_thickness = 0.0;
        cfg.flags = flags::AIM_MULTIPOINT | flags::EXIT_CHEAT;
        cfg.sanitize();
        let aim_fov = cfg.aim_fov;
        assert_eq!(aim_fov, 8.0);
        let aim_smooth = cfg.aim_smooth;
        assert_eq!(aim_smooth, 0.35);
        let aim_max_dist = cfg.aim_max_dist;
        assert_eq!(aim_max_dist, 400.0);
        let esp_max_dist = cfg.esp_max_dist;
        assert_eq!(esp_max_dist, 400);
        let menu_key = cfg.menu_key;
        assert_eq!(menu_key, VK_INSERT);
        let aim_key = cfg.aim_key;
        assert_eq!(aim_key, VK_RBUTTON);
        let box_thickness = cfg.box_thickness;
        assert_eq!(box_thickness, 1.5);
        assert!(cfg.has(flags::MENU_OPEN));
        assert!(!cfg.has(flags::AIM_MULTIPOINT));
        assert!(!cfg.has(flags::EXIT_CHEAT));
        assert!(cfg.has_opt(opt::AIM_BONES_SET));
        assert!(cfg.has_opt(opt::FOV_COLOR_SET));
    }

    #[test]
    fn silent_aim_v2_bit_persists_through_sanitize() {
        let mut cfg = Cfg::defaults();
        assert!(!cfg.has_opt(opt::AIM_SILENT_V2));
        assert!(cfg.set_opt(opt::AIM_SILENT_V2, true));
        cfg.sanitize();
        assert!(cfg.has_opt(opt::AIM_SILENT_V2));
        assert!(cfg.set_opt(opt::AIM_SILENT_V2, false));
        cfg.sanitize();
        assert!(!cfg.has_opt(opt::AIM_SILENT_V2));
    }

    #[test]
    fn packed_mode_settings_roundtrip_and_sanitize() {
        let mut cfg = Cfg::defaults();
        let default_pad1 = cfg.pad[1];
        let default_pad2 = cfg.pad[2];
        assert_eq!(default_pad1, 2);
        assert_eq!(default_pad2, 0);
        let mut reserved = cfg.reserved;
        reserved = with_mode_vis(reserved, 1, 2);
        reserved = with_mode_vis(reserved, 2, 1);
        reserved = with_mode_bone(reserved, 1, 5);
        reserved = with_mode_bone(reserved, 2, 3);
        reserved = with_mode_priority(reserved, 1, 3);
        reserved = with_mode_priority(reserved, 2, 4);
        cfg.reserved = reserved;
        let mut pad1 = with_pad1_theme(default_pad1, 3);
        pad1 = with_pad1_fov_byte(pad1, 1, encode_fov_override_byte(15.5));
        pad1 = with_pad1_fov_byte(pad1, 2, encode_fov_override_byte(6.25));
        cfg.pad[1] = pad1;
        let mut pad2 = with_pad2_motion(default_pad2, true);
        pad2 = with_pad2_hit_byte(pad2, 1, 25);
        pad2 = with_pad2_hit_byte(pad2, 2, 60);
        cfg.pad[2] = pad2;

        cfg.sanitize();
        let bytes = cfg.to_bytes();
        let back = Cfg::from_bytes(&bytes).expect("cfg bytes");
        let back_reserved = back.reserved;
        let back_pad1 = back.pad[1];
        let back_pad2 = back.pad[2];
        assert_eq!(back_reserved, reserved);
        assert_eq!(back_pad1, pad1);
        assert_eq!(back_pad2, pad2);
        assert_eq!(pad1_theme(back_pad1), 3);
        assert_eq!(pad1_fov_byte(back_pad1, 1), 62);
        assert_eq!(pad1_fov_byte(back_pad1, 2), 25);
        assert_eq!(decode_fov_override_byte(pad1_fov_byte(back_pad1, 1)), 15.5);
        assert_eq!(decode_fov_override_byte(pad1_fov_byte(back_pad1, 2)), 6.25);
        assert!(pad2_motion(back_pad2));
        assert_eq!(pad2_hit_byte(back_pad2, 1), 25);
        assert_eq!(pad2_hit_byte(back_pad2, 2), 60);
        assert_eq!(mode_vis_code(back_reserved, 1), 2);
        assert_eq!(mode_vis_code(back_reserved, 2), 1);
        assert_eq!(mode_bone_code(back_reserved, 1), 5);
        assert_eq!(mode_bone_code(back_reserved, 2), 3);
        assert_eq!(mode_priority_code(back_reserved, 1), 3);
        assert_eq!(mode_priority_code(back_reserved, 2), 4);

        // Invalid theme is repaired without touching packed FOV bytes.
        let mut bad = back;
        bad.pad[1] = with_pad1_theme(bad.pad[1], 7);
        bad.sanitize();
        let bad_pad1 = bad.pad[1];
        assert_eq!(pad1_theme(bad_pad1), 2);
        assert_eq!(pad1_fov_byte(bad_pad1, 1), 62);
        assert_eq!(pad1_fov_byte(bad_pad1, 2), 25);

        // FOV bytes below 4 clear to legacy; above 160 clamp; hit above 100 clamps.
        let mut bad = back;
        bad.pad[1] = with_pad1_fov_byte(bad.pad[1], 1, 1);
        bad.pad[1] = with_pad1_fov_byte(bad.pad[1], 2, 200);
        bad.pad[2] = with_pad2_hit_byte(bad.pad[2], 1, 150);
        bad.pad[2] = with_pad2_hit_byte(bad.pad[2], 2, 0);
        bad.sanitize();
        let bad_pad1 = bad.pad[1];
        let bad_pad2 = bad.pad[2];
        let bad_reserved = bad.reserved;
        assert_eq!(pad1_fov_byte(bad_pad1, 1), 0);
        assert_eq!(pad1_fov_byte(bad_pad1, 2), 160);
        assert_eq!(pad2_hit_byte(bad_pad2, 1), 100);
        assert_eq!(pad2_hit_byte(bad_pad2, 2), 0);
        assert_eq!(bad_reserved, reserved);
        assert_eq!(pad1_theme(bad_pad1), 3);

        // Tag mismatch resets all pad bytes and keeps reserved mode bits.
        let mut foreign = back;
        foreign.pad[0] = 0x1234_5678;
        foreign.sanitize();
        let foreign_pad = foreign.pad;
        let foreign_reserved = foreign.reserved;
        assert_eq!(foreign_pad, [CFG_UI_TAG, 2, 0]);
        assert_eq!(foreign_reserved, reserved);
    }

    #[test]
    fn payload_roundtrip() {
        let base = vec![0xAA; 1024];
        let image = build_payload(&base, &[("a.dll", b"hello"), ("b.dll", b"world!")]);
        let parsed = parse_payload(&image).expect("payload");
        assert_eq!(parsed.base, base.as_slice());
        assert_eq!(parsed.get("a.dll"), Some(b"hello".as_slice()));
        assert_eq!(parsed.get("b.dll"), Some(b"world!".as_slice()));
        assert_eq!(parsed.entries.len(), 2);
        assert_eq!(parsed.size, image.len() - 1024 - 16);
    }

    #[test]
    fn rejects_truncated_payload() {
        let image = b"not a loader".to_vec();
        assert!(parse_payload(&image).is_none());
    }

    #[test]
    fn parses_state_datagram() {
        let mut state = State::zeroed();
        state.magic = STATE_MAGIC;
        state.version = VERSION;
        state.seq = 4;
        state.count = 2;
        let mut buf = bytemuck::bytes_of(&state).to_vec();
        let mut ent = Ent::zeroed();
        ent.id = 77;
        ent.name[0] = b'x';
        buf.extend_from_slice(bytemuck::bytes_of(&ent));
        buf.extend_from_slice(bytemuck::bytes_of(&ent));
        let snap = parse_state_packet(&buf).expect("snapshot");
        let seq = snap.state.seq;
        assert_eq!(seq, 4);
        assert_eq!(snap.ents.len(), 2);
        assert_eq!(snap.ents[0].name_str(), "x");
    }

    #[test]
    fn bridge_offsets_roundtrip() {
        let offsets = PyOffsets::default();
        let text = offsets.to_text();
        let parsed = PyOffsets::from_text(&text).expect("bridge.ini");
        assert_eq!(parsed, offsets);
        let empty = PyOffsets::from_text("# comment only\n");
        assert!(empty.is_none());
        let partial = PyOffsets::from_text("gil_ensure = 0x10\n");
        assert!(partial.is_none());
        let decimal = PyOffsets::from_text(
            "gil_ensure=16\n\
             gil_release=32\n\
             run_simple=48\n",
        )
        .expect("decimal offsets");
        assert_eq!(decimal.gil_release, 32);
        // Keys added after the first release are optional, and an omitted key
        // stays unresolved (0 = scan) instead of inheriting another build's RVA.
        assert_eq!(decimal.run_string, 0);
        assert_eq!(decimal.current_frame, PyOffsets::DEFAULT_CURRENT_FRAME);
    }

    #[test]
    fn bridge_offsets_accept_extended_keys() {
        let parsed = PyOffsets::from_text(
            "gil_ensure=1\n\
             gil_release=2\n\
             run_simple=3\n\
             run_string=4\n\
             tstate_get=5\n\
             add_module_ref=6\n\
             module_get_dict=7\n\
             err_print=8\n\
             current_frame=0x50\n\
             frame_globals=0x20\n",
        )
        .expect("extended bridge.ini");
        assert_eq!(parsed.run_string, 4);
        assert_eq!(parsed.tstate_get, 5);
        assert_eq!(parsed.add_module_ref, 6);
        assert_eq!(parsed.module_get_dict, 7);
        assert_eq!(parsed.err_print, 8);
        assert_eq!(parsed.current_frame, 0x50);
        assert_eq!(parsed.frame_globals, 0x20);
    }
}
