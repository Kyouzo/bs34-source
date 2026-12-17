// Shared config layout between overlay.cpp and the Menu34 UI.
// Keep in sync with overlay.cpp's Cfg (do not reorder — it's serialized).
#pragma once
#include <cstdint>
#include <algorithm>
#include <cmath>

#pragma pack(push, 1)
struct Cfg {
    uint32_t magic;
    uint32_t version;
    uint32_t seq;
    uint32_t flags;
    uint32_t apply_seq;
    int32_t  apply_type;
    uint32_t apply_item;
    int32_t  aim_key;
    uint32_t col_fov; // Reuses the unused key slot; serialized size/offsets stay unchanged.
    int32_t  menu_key;
    float    aim_fov;
    float    aim_smooth;
    float    aim_max_dist;
    float    human_smooth; // Reuses the former unused FOV slot; serialized layout is unchanged.
    float    humanize;
    int32_t  aim_bone;
    int32_t  esp_max_dist;
    uint32_t reserved;
    uint32_t col_box;
    uint32_t col_box_hidden;
    uint32_t col_team;
    uint32_t col_monster;
    uint32_t col_skel;
    uint32_t col_line;
    uint32_t col_name;
    uint32_t col_gun;
    uint32_t col_dist;
    uint32_t col_health;
    uint32_t col_headdot;
    uint32_t col_count;
    uint32_t esp_style;
    float    box_thickness;
    uint32_t skin_hero_item;
    uint32_t skin_gun_item;
    uint32_t skin_knife_item;
    uint32_t auto_skin;
    uint32_t col_armor;
    uint32_t pad[3];
};
#pragma pack(pop)

enum : uint32_t {
    F_MENU_OPEN      = 1u << 0,
    F_ESP            = 1u << 1,
    F_ESP_BOX        = 1u << 2,
    F_ESP_SKELETON   = 1u << 3,
    F_ESP_LINE       = 1u << 4,
    F_ESP_NAME       = 1u << 5,
    F_ESP_GUN        = 1u << 6,
    F_ESP_DISTANCE   = 1u << 7,
    F_ESP_HEALTH     = 1u << 8,
    F_ESP_HEADDOT    = 1u << 9,
    F_ESP_TEAM       = 1u << 10,
    F_ESP_VISIBLE    = 1u << 11,
    F_ESP_COUNT      = 1u << 12,
    F_AIM            = 1u << 13,
    F_AIM_VISIBLE    = 1u << 14,
    F_AIM_TEAM       = 1u << 15,
    F_AIM_FOV_CIRCLE = 1u << 16,
    F_AIM_HUMANIZE   = 1u << 17,
    F_AIM_PREDICT    = 1u << 18,
    F_ESP_ARMOR      = 1u << 19,
    F_UNLOCK_EFFECTS = 1u << 20,
    F_BLOCK_REPORT   = 1u << 21,
    F_SKIN_CURRENT   = 1u << 22,
    F_RECOIL         = 1u << 23,
    F_AIM_MULTIPOINT = 1u << 24,
    F_FORCE_KILLFX   = 1u << 25,
    F_EXIT_CHEAT     = 1u << 26,
    F_ESP_CORNER     = 1u << 27,
    F_ESP_OUTLINE    = 1u << 28,
    F_ESP_GRADIENT   = 1u << 29,
    F_ESP_SHADOW     = 1u << 30,
    F_ESP_FILLED     = 1u << 31,
};

inline constexpr uint32_t CFG_UI_TAG = 0x55490001;
inline constexpr uint32_t ESP_LINE_ORIGIN_MASK = 3u; // Bottom=0, Top=1, Mid=2.
inline constexpr uint32_t ESP_OFFSCREEN_ARROW = 1u << 2;
bool SaveConfiguration();
const char* ConfigurationStatus();

inline constexpr uint32_t OPT_AIM_IGNORE_KNOCKED = 1u << 1;
inline constexpr uint32_t OPT_AIM_BONES_SET = 1u << 2;
inline constexpr uint32_t OPT_ESP_RADAR = 1u << 3;
inline constexpr uint32_t OPT_AIM_SILENT = 1u << 5;
inline constexpr uint32_t OPT_FOV_COLOR_SET = 1u << 4;
inline constexpr uint32_t OPT_AIM_SILENT_V2 = 1u << 6;
inline constexpr uint32_t OPT_AIM_HEAD = 1u << 8;
inline constexpr uint32_t OPT_AIM_NECK = 1u << 9;
inline constexpr uint32_t OPT_AIM_BODY = 1u << 10;
// Movement family. Read by pyexec\bs_movement.py out of the free `reserved`
// bits; the overlay only writes them, the module owns the behaviour.
inline constexpr uint32_t OPT_MOVE_FLY      = 1u << 11;
inline constexpr uint32_t OPT_MOVE_HIGHJUMP = 1u << 12;
// 1u << 13 retired: fast parachute removed. The bit stays vacant so saved
// configs keep their existing meaning.
inline constexpr uint32_t OPT_MOVE_SPEED    = 1u << 14;
inline constexpr uint32_t OPT_MOVE_TELEKILL = 1u << 15;
inline constexpr uint32_t OPT_AIM_BONE_MASK = OPT_AIM_HEAD | OPT_AIM_NECK | OPT_AIM_BODY;
static_assert((OPT_AIM_SILENT & (OPT_AIM_IGNORE_KNOCKED | OPT_AIM_BONES_SET | OPT_ESP_RADAR |
                               OPT_FOV_COLOR_SET | OPT_AIM_BONE_MASK)) == 0);
static_assert((OPT_AIM_SILENT_V2 & (OPT_AIM_IGNORE_KNOCKED | OPT_AIM_BONES_SET | OPT_ESP_RADAR |
                                  OPT_FOV_COLOR_SET | OPT_AIM_SILENT | OPT_AIM_BONE_MASK |
                                  OPT_MOVE_FLY | OPT_MOVE_HIGHJUMP | OPT_MOVE_SPEED |
                                  OPT_MOVE_TELEKILL)) == 0);

// Per-mode silent-aim settings packed into reserved bits 16..31, pad[1] bits
// 3..18 and pad[2] bits 1..16. Zero keeps the legacy shared behaviour.
inline constexpr uint32_t MODE_VIS_SHIFT_V1 = 16;
inline constexpr uint32_t MODE_VIS_SHIFT_V2 = 18;
inline constexpr uint32_t MODE_VIS_MASK = 3u;
inline constexpr uint32_t MODE_BONE_SHIFT_V1 = 20;
inline constexpr uint32_t MODE_BONE_SHIFT_V2 = 23;
inline constexpr uint32_t MODE_BONE_MASK = 7u;
inline constexpr uint32_t MODE_PRIO_SHIFT_V1 = 26;
inline constexpr uint32_t MODE_PRIO_SHIFT_V2 = 29;
inline constexpr uint32_t MODE_PRIO_MASK = 7u;
inline constexpr uint32_t MODE_PACKED_MASK = 0xFFFF0000u;
static_assert(((MODE_VIS_MASK << MODE_VIS_SHIFT_V1) | (MODE_VIS_MASK << MODE_VIS_SHIFT_V2) |
               (MODE_BONE_MASK << MODE_BONE_SHIFT_V1) | (MODE_BONE_MASK << MODE_BONE_SHIFT_V2) |
               (MODE_PRIO_MASK << MODE_PRIO_SHIFT_V1) | (MODE_PRIO_MASK << MODE_PRIO_SHIFT_V2)) == MODE_PACKED_MASK);
static_assert((MODE_PACKED_MASK & (OPT_AIM_IGNORE_KNOCKED | OPT_AIM_BONES_SET | OPT_ESP_RADAR |
                                   OPT_FOV_COLOR_SET | OPT_AIM_SILENT | OPT_AIM_SILENT_V2 |
                                   OPT_AIM_BONE_MASK | OPT_MOVE_FLY | OPT_MOVE_HIGHJUMP |
                                   OPT_MOVE_SPEED | OPT_MOVE_TELEKILL)) == 0);

inline uint32_t ModeVisCode(uint32_t reserved, int mode)
{
    const uint32_t shift = mode == 2 ? MODE_VIS_SHIFT_V2 : MODE_VIS_SHIFT_V1;
    return (reserved >> shift) & MODE_VIS_MASK;
}
inline uint32_t WithModeVis(uint32_t reserved, int mode, uint32_t code)
{
    const uint32_t shift = mode == 2 ? MODE_VIS_SHIFT_V2 : MODE_VIS_SHIFT_V1;
    reserved &= ~(MODE_VIS_MASK << shift);
    return reserved | ((code & MODE_VIS_MASK) << shift);
}
inline uint32_t ModeBoneCode(uint32_t reserved, int mode)
{
    const uint32_t shift = mode == 2 ? MODE_BONE_SHIFT_V2 : MODE_BONE_SHIFT_V1;
    return (reserved >> shift) & MODE_BONE_MASK;
}
inline uint32_t WithModeBone(uint32_t reserved, int mode, uint32_t code)
{
    const uint32_t shift = mode == 2 ? MODE_BONE_SHIFT_V2 : MODE_BONE_SHIFT_V1;
    reserved &= ~(MODE_BONE_MASK << shift);
    return reserved | ((code & MODE_BONE_MASK) << shift);
}
inline uint32_t ModePriorityCode(uint32_t reserved, int mode)
{
    const uint32_t shift = mode == 2 ? MODE_PRIO_SHIFT_V2 : MODE_PRIO_SHIFT_V1;
    return (reserved >> shift) & MODE_PRIO_MASK;
}
inline uint32_t WithModePriority(uint32_t reserved, int mode, uint32_t code)
{
    const uint32_t shift = mode == 2 ? MODE_PRIO_SHIFT_V2 : MODE_PRIO_SHIFT_V1;
    reserved &= ~(MODE_PRIO_MASK << shift);
    return reserved | ((code & MODE_PRIO_MASK) << shift);
}
inline uint32_t WithModeField(uint32_t reserved, int mode, uint32_t vis, uint32_t bone, uint32_t prio)
{
    reserved = WithModeVis(reserved, mode, vis);
    reserved = WithModeBone(reserved, mode, bone);
    return WithModePriority(reserved, mode, prio);
}

inline constexpr uint32_t PAD1_THEME_MASK = 0x7u;
inline constexpr uint32_t PAD1_FOV_V1_SHIFT = 3;
inline constexpr uint32_t PAD1_FOV_V2_SHIFT = 11;
inline constexpr uint32_t PAD_FOV_MASK = 0xFFu;
inline constexpr uint32_t PAD2_MOTION_BIT = 1u << 0;
inline constexpr uint32_t PAD2_HIT_V1_SHIFT = 1;
inline constexpr uint32_t PAD2_HIT_V2_SHIFT = 9;
inline constexpr uint32_t PAD_HIT_MASK = 0xFFu;
static_assert((PAD_FOV_MASK << PAD1_FOV_V1_SHIFT) == 0x7F8u);
static_assert((PAD_FOV_MASK << PAD1_FOV_V2_SHIFT) == 0x7F800u);
static_assert((PAD_HIT_MASK << PAD2_HIT_V1_SHIFT) == 0x1FEu);
static_assert((PAD_HIT_MASK << PAD2_HIT_V2_SHIFT) == 0x1FE00u);

inline uint32_t Pad1Theme(uint32_t pad1) { return pad1 & PAD1_THEME_MASK; }
inline uint32_t WithPad1Theme(uint32_t pad1, uint32_t theme)
{
    return (pad1 & ~PAD1_THEME_MASK) | (theme & PAD1_THEME_MASK);
}
inline uint32_t Pad1FovByte(uint32_t pad1, int mode)
{
    const uint32_t shift = mode == 2 ? PAD1_FOV_V2_SHIFT : PAD1_FOV_V1_SHIFT;
    return (pad1 >> shift) & PAD_FOV_MASK;
}
inline uint32_t WithPad1FovByte(uint32_t pad1, int mode, uint32_t byte)
{
    const uint32_t shift = mode == 2 ? PAD1_FOV_V2_SHIFT : PAD1_FOV_V1_SHIFT;
    pad1 &= ~(PAD_FOV_MASK << shift);
    return pad1 | ((byte & PAD_FOV_MASK) << shift);
}
inline bool Pad2Motion(uint32_t pad2) { return (pad2 & PAD2_MOTION_BIT) != 0; }
inline uint32_t WithPad2Motion(uint32_t pad2, bool motion)
{
    return motion ? (pad2 | PAD2_MOTION_BIT) : (pad2 & ~PAD2_MOTION_BIT);
}
inline uint32_t Pad2HitByte(uint32_t pad2, int mode)
{
    const uint32_t shift = mode == 2 ? PAD2_HIT_V2_SHIFT : PAD2_HIT_V1_SHIFT;
    return (pad2 >> shift) & PAD_HIT_MASK;
}
inline uint32_t WithPad2HitByte(uint32_t pad2, int mode, uint32_t byte)
{
    const uint32_t shift = mode == 2 ? PAD2_HIT_V2_SHIFT : PAD2_HIT_V1_SHIFT;
    pad2 &= ~(PAD_HIT_MASK << shift);
    return pad2 | ((byte & PAD_HIT_MASK) << shift);
}

// FOV override byte: 0 = legacy shared FOV, otherwise quarter degrees in 4..160.
inline uint32_t EncodeFovOverrideByte(float fov)
{
    if (!(fov > 0.f) || !std::isfinite(fov))
        return 0;
    const float clamped = std::clamp(fov, 1.f, 40.f);
    return static_cast<uint32_t>(std::lround(clamped * 4.f)) & PAD_FOV_MASK;
}
inline float DecodeFovOverrideByte(uint32_t byte)
{
    const uint32_t clamped = std::clamp(byte, 4u, 160u);
    return static_cast<float>(clamped) / 4.f;
}
inline uint32_t SanitizeFovByte(uint32_t byte)
{
    if (byte == 0 || byte >= 4u)
        return std::min(byte, 160u);
    return 0u;
}
inline uint32_t SanitizeHitByte(uint32_t byte)
{
    return std::min(byte, 100u);
}

extern Cfg  g_cfg;
extern bool g_cfg_dirty;

inline bool Has(uint32_t f) { return (g_cfg.flags & f) != 0; }
inline void SetF(uint32_t f, bool on) {
    uint32_t prev = g_cfg.flags;
    g_cfg.flags = on ? (g_cfg.flags | f) : (g_cfg.flags & ~f);
    if (g_cfg.flags != prev) g_cfg_dirty = true;
}
