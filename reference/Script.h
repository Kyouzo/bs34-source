#pragma once
#include <string>

// Python Script embedded into the DLL - v5 ULTRA DEFINITIVA
// Dividido em partes para evitar erro C2026 de string muito grande no MSVC

const std::string script_part1 = R"raw(
import json
import os
import sys
import gc
import functools
import random
import uuid
import time

_CACHED_CONFIG = {}
_LAST_CONFIG_TIME = 0
CONFIG_PATH = r"C:\BloodStrikeMods\skin_config.json"

def get_config():
    global _CACHED_CONFIG, _LAST_CONFIG_TIME
    now = time.time()
    if now - _LAST_CONFIG_TIME < 1.0:
        return _CACHED_CONFIG
    try:
        if os.path.exists(CONFIG_PATH):
            with open(CONFIG_PATH, "r") as f:
                _CACHED_CONFIG = json.load(f)
                _LAST_CONFIG_TIME = now
                return _CACHED_CONFIG
    except: pass
    return _CACHED_CONFIG or {}

WEAPON_DATA = {
    1:  {"name": "M4A1",    "skins": [11199011, 11199025, 11199021, 11100014, 11199022, 11100011, 11100012, 11100016, 11100018, 11100020, 11100030, 11199003, 11199004, 11199017, 11199020]},
    40: {"name": "AK47",    "skins": [101199015, 1011990155, 101199010, 101199011, 101100006, 101100010, 101100013, 101100014, 101100015, 101100017, 101100018, 101199012, 101100027, 101199002, 101100030, 101100016, 101100022, 101100021, 101100019]},
    88: {"name": "SCAR",    "skins": [231199016, 231100023, 231199006, 231100024, 231199007, 231199005, 231199008, 231199009, 231199010, 231100010, 231100016, 231100019, 231100022, 231100014, 231100017, 231100027, 231100030, 231100026]},
    98: {"name": "AUG",     "skins": [291199017, 291199020, 2911990213, 291100010, 291100011, 291199018]},
    72: {"name": "KAG6",    "skins": [391199013, 3911990132, 141199011, 141199012, 141199009, 391199014, 391199017, 141100010, 141100012, 141100014, 141100015, 11100017]},
    91: {"name": "VSS",     "skins": [251100016, 251100015, 251100014, 251100013, 251100012, 251100009]},
    93: {"name": "AR97",    "skins": [271199002, 271199003]},
    101:{"name": "MCX",     "skins": [311199006]},
    102:{"name": "FAL",     "skins": [321199005]},
    114:{"name": "FN2000",  "skins": [371199005]},
    115:{"name": "GALIL",   "skins": [381199017, 381199010, 3811990105, 3811990107]},
    131:{"name": "SPEAR",   "skins": [4411990072]},
    121:{"name": "QBZ95",   "skins": [3911990124]},
    2:  {"name": "MP5",     "skins": [21199019, 211990193, 21100009, 21100011, 21100005, 21100006, 21199011, 21100002]},
    38: {"name": "VECTOR",  "skins": [81199017, 81100017, 81100018, 81199009, 81199007, 81199005, 81100014, 81199013]},
    75: {"name": "URB",     "skins": [161199003, 161199009, 161100008, 161100010, 161199004, 161199006]},
    76: {"name": "MP7",     "skins": [171100011, 171199001, 171100012, 171100014, 171100008, 171199005, 171199013, 171199002]},
    90: {"name": "P90",     "skins": [241199014, 241199004, 241199009, 241100010, 241100002, 241100011, 241100012, 241100013]},
    110:{"name": "UZI",     "skins": [351199050, 351199008, 351199013, 351199005, 351199012, 351199003, 351199006, 351199007, 351199009, 351199010]},
    77: {"name": "M700",    "skins": [181199011, 181100020, 181199002, 181199006, 181199009, 181100011, 181199010, 181100008, 181100012, 181100016]},
    103:{"name": "KAR98",   "skins": [331100003, 331199006, 331199003]},
    71: {"name": "KALA",    "skins": [131100008, 131100001, 131199008, 131100013, 131199007]},
    34: {"name": "ORIGIN",  "skins": [61199002, 61100011, 61100014, 61100013, 61100018]},
    15: {"name": "GLOCK",   "skins": [41100010, 41199005]},
    888888:{"name": "ALL_KNIVES", "skins": [11000006, 11000008, 11000009, 11000014, 11000016, 11000015, 31000007, 11000018, 31000015, 11000012, 11000007, 331100001, 101, 21000010, 21000008, 11000011, 11000013, 91000001, 132, 133, 51000004, 91000002]},
    147:{"name": "KNIFE_147",  "skins": [91000002]},
    247:{"name": "NEW_W",   "skins": [4130000010]},
    79: {"name": "MP155",   "skins": [201100002, 201100001, 201199010, 201199002, 201100004, 201100011, 201100012, 201100013, 201100014]},
    83: {"name": "UMP",     "skins": [221100009, 221100008]},
    122:{"name": "DESERT_EAGLE", "skins": [401199009, 401199008, 401199003, 401199005, 401199007]},
    129:{"name": "UMP",     "skins": [431199010, 431199002, 431199003, 431199004, 431199006]},
    133:{"name": "SVD",     "skins": [451199001, 451199002, 451199003, 451199004, 451199005]},
    138:{"name": "M82A1",   "skins": [481199002]},
    126:{"name": "DOSE",    "skins": [421199012, 421199002, 421199003, 421199006]}
}
)raw";

const std::string script_part2 = R"raw(
def log_msg(msg):
    try:
        import socket
        _sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        _sock.sendto(str(msg).encode(), ("127.0.0.1", 27016))
        _sock.close()
    except: pass
    try:
        import time
        with open(r"C:\BloodStrikeMods\python_debug.log", "a") as f:
            f.write(f"[{time.strftime('%H:%M:%S')}] {msg}\n")
    except: pass

log_msg("[PY-INIT] Script part 2 loading...")

def log_to_udp(msg):
    log_msg(msg)

try:
    import gclient.gameplay.match_util as mu
except:
    mu = None

_CACHED_CONFIG = {}
_LAST_CONFIG_TIME = 0
CONFIG_PATH = r"C:\BloodStrikeMods\skin_config.json"

def get_config():
    global _CACHED_CONFIG, _LAST_CONFIG_TIME
    import time
    now = time.time()
    if now - _LAST_CONFIG_TIME < 1.0: # Cache for 1 second
        return _CACHED_CONFIG
        
    try:
        if os.path.exists(CONFIG_PATH):
            with open(CONFIG_PATH, "r") as f:
                _CACHED_CONFIG = json.load(f)
                _LAST_CONFIG_TIME = now
                return _CACHED_CONFIG
    except: pass
    return _CACHED_CONFIG or {}

WEAPON_REGISTRY = []

def apply_evo_effects(obj, skin_id):
    if not obj: return
    cfg = get_config()
    for attr in ['evo_level', 'cur_evo_level', 'weapon_level', 'level', 'kill_upgrade_level']:
        if hasattr(obj, attr): setattr(obj, attr, 10)
    
    if hasattr(obj, 'SetNoNearPlaneClip'):
        obj.SetNoNearPlaneClip(True)

    if cfg.get("death_effect") or True:
        for attr in ['is_best_skin', 'has_guise_dlc', 'is_gun_dlc_exists', 'is_evolve_weapon', 'enable_evo', 'is_evo']:
            if hasattr(obj, attr): setattr(obj, attr, True)
                
        for s_attr in ['guise_id', 'guise_item_id', 'lobby_item_id']:
            if hasattr(obj, s_attr): setattr(obj, s_attr, skin_id)

        try:
            def patch_dict(d):
                if not isinstance(d, dict): return d
                ex_flags = [
                    'enable_guise_death_effect', 'enable_guise_death_vfx', 'kill_effect', 
                    'is_digitization', 'enable_digitization', 'enable_kill_avatar_effect',
                    'enable_kill_racer_effect', 'show_kill_avatar', 'is_racer_weapon',
                    'enable_hit_effect', 'enable_hit_vfx', 'hit_effect', 'hit_vfx',
                    'enable_bullet_trace', 'bullet_trace', 'enable_trail_effect', 'trail_effect',
                    'enable_kill_broadcast', 'kill_broadcast', 'enable_special_reload', 'special_reload',
                    'enable_inspect_anim', 'inspect_anim', 'enable_muzzle_vfx', 'muzzle_vfx',
                    'enable_kill_hud', 'kill_hud', 'enable_kill_sound', 'kill_sound'
                ]
                for k in ex_flags: d[k] = True
                
                # Forçar IDs e níveis máximos
                d['guise_death_effect_id'] = skin_id
                d['digitization_effect_id'] = skin_id
                d['hit_effect_id'] = skin_id
                d['bullet_trace_id'] = skin_id
                d['kill_broadcast_id'] = skin_id
                d['kill_hud_id'] = skin_id
                d['muzzle_vfx_id'] = skin_id
                d['kill_avatar_level'] = 10
                d['evo_level'] = 10
                d['cur_evo_level'] = 10
                return d

            if hasattr(obj, 'guise_template_data'):
                val = getattr(obj, 'guise_template_data')
                if callable(val):
                    orig = val() or {}
                    patched = patch_dict(dict(orig))
                    obj.guise_template_data = lambda *a, **kw: patched
                elif isinstance(val, dict): patch_dict(val)
            
            # Forçar configurações globais para garantir visibilidade
            try:
                from gclient.gamesystem.uisettingnew.setting_mgr import SettingMgr
                mgr = SettingMgr.instance()
                mgr.set_setting_value('hit_notice_mode', 1)
                mgr.set_setting_value('use_default_hit_effect', False)
                mgr.set_setting_value('enable_kill_avatar_effect', True)
                mgr.set_setting_value('enable_kill_broadcast', True)
            except: pass
        except: pass

def trigger_my_kill_effect():
    try:
        global WEAPON_REGISTRY
        for wp in WEAPON_REGISTRY[:]:
            if getattr(wp, '_is_destroyed', False):
                WEAPON_REGISTRY.remove(wp)
                continue
            if getattr(wp, 'is_using', False):
                sid = getattr(wp, 'SkinID', 0)
                if sid:
                    apply_evo_effects(wp, sid)
                    for m in ('PlayKillAvatarEffect', 'PlayRacerEffect', 'PlayKillAvatarSound', 'RefreshKillCounterForChangeGuise', 'RefreshKillUpgradeModel', 'UpdateRacerEffect', 'RefreshGuiseEffect'):
                        fn = getattr(wp, m, None)
                        if fn:
                            try:
                                if m == 'PlayKillAvatarSound': fn(True)
                                else: fn()
                            except: pass
    except: pass

def _looks_like_hit_event(cur_result):
    try:
        if cur_result is None:
            return False
        if isinstance(cur_result, dict):
            for k in ("hit_result", "hit", "target_id", "hit_pos", "hit_normal", "collision", "collide"):
                if k in cur_result:
                    return True
            return False
        for attr in ("hit_result", "hit", "target_id", "hit_pos", "hit_normal", "collision", "collide"):
            if hasattr(cur_result, attr):
                return True
    except:
        pass
    return False

def trigger_legendary_impact_effect(cur_result = None):
    try:
        cfg = get_config()
        if not cfg.get("impact_effect", True):
            return
            
        # Tentar injetar o hit_effect_id diretamente no resultado do feitiço (OnSpellResult)
        if cur_result:
            try:
                hit_effect = None
                if hasattr(cur_result, 'hit_effect'):
                    hit_effect = cur_result.hit_effect
                elif isinstance(cur_result, dict):
                    hit_effect = cur_result.get('hit_effect')
                
                if hit_effect:
                    wid = 0
                    if hasattr(hit_effect, 'weapon_id'): wid = hit_effect.weapon_id
                    elif isinstance(hit_effect, dict): wid = hit_effect.get('weapon_id', 0)
                    
                    if wid:
                        skin_id = cfg.get(str(wid)) or cfg.get("888888")
                        if skin_id:
                            sid = int(skin_id)
                            log_to_udp(f"[PY-LOG] Injecting impact {sid} for weapon {wid}")
                            for attr in ('hit_effect_id', 'hit_vfx_id', 'bullet_trace_id', 'death_effect_id', 'digitization_effect_id', 'extra_effect_id'):
                                if hasattr(hit_effect, attr): setattr(hit_effect, attr, sid)
                                elif isinstance(hit_effect, dict): hit_effect[attr] = sid
                            
                            if hasattr(hit_effect, 'no_effect'): setattr(hit_effect, 'no_effect', False)
                            elif isinstance(hit_effect, dict): hit_effect['no_effect'] = False
                            
                            # Forçar flags de kill
                            for flag in ('is_kill', 'is_headshot', 'is_last_hit'):
                                if hasattr(cur_result, flag) and getattr(cur_result, flag):
                                    if hasattr(hit_effect, 'enable_death_effect'): setattr(hit_effect, 'enable_death_effect', True)
                                    elif isinstance(hit_effect, dict): hit_effect['enable_death_effect'] = True
            except Exception as e:
                log_to_udp(f"[PY-ERR] trigger_legendary_impact_effect inject: {e}")

        global WEAPON_REGISTRY
        for wp in WEAPON_REGISTRY[:]:
            try:
                if getattr(wp, '_is_destroyed', False):
                    WEAPON_REGISTRY.remove(wp)
                    continue
                if not getattr(wp, 'is_using', False):
                    continue
                sid = int(getattr(wp, 'SkinID', 0) or 0)
                if sid <= 0: continue
                
                apply_evo_effects(wp, sid)
                
                # Forçar atualização visual
                for fn_name in ('UpdateGuise', 'PlayRacerEffect', 'PlayKillAvatarEffect', 'CheckHeroSkinEffect'):
                    fn = getattr(wp, fn_name, None)
                    if fn:
                        try: fn()
                        except: pass
            except: pass
    except: pass
)raw";

const std::string script_part3 = R"raw(
log_msg("[PY-INIT] Script part 3 loading...")
import gc, time, random, json

def update_config_values(updates):
    cfg = get_config()
    cfg.update(updates)
    try:
        with open(r'C:\BloodStrikeMods\skin_config.json', 'w') as f:
            json.dump(cfg, f)
    except: pass

CAMERA_CACHE = []

def force_apply_now():
    try:
        cfg = get_config()
        # log_msg("[SKIN-REFRESH] Iniciando refresh agressivo...")
        
        # 0. Tenta reinstalar hooks se falharam
        if "try_install_lobby_hook" in globals():
            try_install_lobby_hook()
        
        # 1. Varredura e Injeção em Objetos de Arma
        for obj in gc.get_objects():
            try:
                obj_type = str(type(obj))
                if any(x in obj_type for x in ["WeaponCase", "LobbyWeapon", "WeaponModel", "WeaponView", "WeaponEntity", "GunModel", "PlayerAvatar", "AvatarModel", "HallModelComponent", "HallShowModel"]):
                    wid = getattr(obj, "WID", 0) or getattr(obj, "weapon_id", 0) or getattr(obj, "gun_id", 0) or getattr(obj, "cur_weapon_id", 0)
                    sid = cfg.get(str(wid))
                    if sid:
                        sid = int(sid)
                        log_msg(f"[SKIN-APPLY] WID:{wid} Skin:{sid} em {obj_type}")
                        for attr in ["SkinID", "WeaponSkinID", "skin_id", "guise_id", "template_id", "skin_template_id"]:
                            try: setattr(obj, attr, sid)
                            except: pass
                        
                        if hasattr(obj, "RefreshWeaponBody"): obj.RefreshWeaponBody()
                        if hasattr(obj, "ResetModel"): obj.ResetModel()
                        if hasattr(obj, "UpdateAppearance"): obj.UpdateAppearance()
            except: pass
        
        # 3. Injeção Direta no Avatar (Eren/Lobby)
        avatar = getattr(genv, 'avatar', None)
        if avatar:
            try:
                # Tenta injetar no modelo 3D do avatar
                for attr in ["weapon", "cur_weapon", "lobby_weapon", "weapon_model"]:
                    w_obj = getattr(avatar, attr, None)
                    if w_obj:
                        wid = getattr(w_obj, "WID", 0) or getattr(w_obj, "gun_id", 0)
                        sid = cfg.get(str(wid))
                        if sid:
                            sid = int(sid)
                            for s_attr in ["SkinID", "WeaponSkinID", "skin_id", "template_id"]:
                                try: setattr(w_obj, s_attr, sid)
                                except: pass
                            if hasattr(w_obj, "RefreshWeaponBody"): w_obj.RefreshWeaponBody()
                
                # Forçar refresh do Avatar
                if hasattr(avatar, "RefreshWeapon"): avatar.RefreshWeapon()
            except: pass
            
    except Exception as e:
        log_msg(f"[FORCE-ERR] {e}")
        
        # 4. Atualizar FOV das Cameras
        try:
            w_fov = float(cfg.get("WORLD_FOV", 0))
            v_fov = float(cfg.get("VIEWMODEL_FOV", 0))
            
            # Global Config Force
            try:
                import GlobalData
                if w_fov > 10:
                    if hasattr(GlobalData, "scene_view_fov"): GlobalData.scene_view_fov = w_fov
                    if hasattr(GlobalData, "scene_view_fov_show"): GlobalData.scene_view_fov_show = w_fov
            except: pass

            for obj in gc.get_objects():
                if "Camera" in str(type(obj)) and hasattr(obj, "SetFov"):
                    if obj not in CAMERA_CACHE:
                        CAMERA_CACHE.append(obj)
                    try:
                        if w_fov > 10: obj.SetFov(w_fov)
                        if v_fov > 10: obj.SetAffiliatedFov(v_fov)
                    except: pass
        except: pass
        
    except Exception as e:
        log_to_udp(f"[PY-ERR] force_apply_now: {e}")

def apply_stealth_bypass():
    try:
        from gclient.client_env import GeneralLog
        try:
            from gclient.util import gun_skin_util
            def hooked_check_owned(skin_id, *args, **kwargs):
                return True
            gun_skin_util.CheckGunSkinOwned = hooked_check_owned
            log_msg("[BYPASS] Hooked CheckGunSkinOwned (OK)")
        except: pass

        _old_log = GeneralLog.log
        def hooked_log(log_type, data, *args, **kwargs):
            forbidden = ["phydrive_serial", "udid", "mac_addr", "imei", "device_id", "plugin", "cheat", "illegal", "mismatch", "skin_id"]
            log_str = str(data).lower()
            if any(word in log_str for word in forbidden):
                if isinstance(data, dict):
                    if "phydrive_serial" in data: data["phydrive_serial"] = f"SER-{random.randint(100000,999999)}"
                    if "udid" in data: data["udid"] = "".join(random.choices("0123456789abcdef", k=32))
                    if any(x in log_str for x in ["cheat", "plugin", "illegal"]):
                        return None
                else:
                    return None
            return _old_log(log_type, data, *args, **kwargs)
        GeneralLog.log = hooked_log

        try:
            from gclient.gamesystem.entities.avatarmembers import cimp_anti_plugin
            fake_id = "".join(random.choices("ABCDEF0123456789", k=16))
            cimp_anti_plugin.GeneratePhyDriveSerial = lambda *a, **k: fake_id
            cimp_anti_plugin.MARK_FILE_PHYSIC_SER = fake_id
            if hasattr(cimp_anti_plugin, "GetTextCRC"):
                cimp_anti_plugin.GetTextCRC = lambda *a, **k: 0
            log_msg("[BYPASS] Anti-Plugin Spoofing (OK)")
        except: pass
        log_msg("[BYPASS] Stealth system active.")
    except Exception as e:
        log_msg(f"[PY-ERR] Stealth bypass fail: {e}")
)raw";

const std::string script_part4 = R"raw(
log_msg("[PY-INIT] Script part 4 loading...")
def setup_skin_hooks():
    try:
        import gclient.gameplay.util.mark_util as mu
        from gclient.gameplay.logic_base.entities.combat_avatar import CombatAvatar
        if not hasattr(CombatAvatar, '_hk_weapon_change'):
            CombatAvatar._hk_weapon_change = CombatAvatar._on_set_cur_weapon_guid_server
            def hked_weapon_change(self, old):
                res = self._hk_weapon_change(old)
                try:
                    wp = self.GetCurWeaponCase()
                    if wp:
                        wid = getattr(wp, 'weapon_id', 'Unknown')
                        log_msg(f"[INTERCEPTOR] Arma em Mao -> ID: {wid}")
                        # Re-aplicar skins ao trocar de arma para não perder o efeito
                        force_apply_now()
                except: pass
                return res
            CombatAvatar._on_set_cur_weapon_guid_server = hked_weapon_change

        from gclient.gameplay.logic_base.models.avatar_model import AvatarModel
        if not hasattr(AvatarModel, '_hk_onLoaded_avatar'):
            AvatarModel._hk_onLoaded_avatar = AvatarModel.onLoaded
            def hked_avatar_onLoaded(self, *a, **kw):
                res = self._hk_onLoaded_avatar(*a, **kw)
                try:
                    cfg = get_config()
                    sid = cfg.get("CHARACTER")
                    if sid and hasattr(self, "SetSkin"):
                        self.SetSkin(int(sid))
                        self._last_applied_skin = str(sid)
                except: pass
                return res
            AvatarModel.onLoaded = hked_avatar_onLoaded

        import gclient.gameplay.logic_base.equips.weapon_case as wp_case
        if not hasattr(wp_case.WeaponCase, '_hk_refresh_body'):
            wp_case.WeaponCase._hk_refresh_body = wp_case.WeaponCase.RefreshWeaponBody
            def hked_refresh_body(self, *a, **kw):
                try:
                    cfg = get_config()
                    wid = getattr(self, "WID", 0) or getattr(self, "weapon_id", 0)
                    sid = cfg.get(str(wid)) or (cfg.get("888888") if wid > 500 else None)
                    if sid:
                        sid = int(sid)
                        log_msg(f"[SKIN-APPLY] Aggressive refresh for WID:{wid} Skin:{sid}")
                        # IDs Principais
                        self.SkinID = sid
                        self.WeaponSkinID = sid
                        self.skin_id = sid
                        self.guise_id = sid
                        self.template_id = sid
                        
                        # Atributos de Aparência
                        for prop in ["show_guise_hit_effect", "show_guise_bullet_trace", "is_best_skin", "has_guise_dlc"]:
                            try: setattr(self, prop, True)
                            except: pass
                            
                        # Forçar nível máximo se for skin Evo
                        if hasattr(self, 'SkinLevel'): self.SkinLevel = 9
                        if hasattr(self, 'skin_level'): self.skin_level = 9
                        
                        # Skills de Skin (Evo)
                        if hasattr(self, 'SkinSkillIDs'):
                            self.SkinSkillIDs = [sid * 100 + i for i in range(1, 8)]
                        
                        # Tentar aplicar no modelo interno se existir
                        if hasattr(self, 'model') and self.model:
                            try: 
                                self.model.SkinID = sid
                                self.model.WeaponSkinID = sid
                            except: pass
                except: pass
                return self._hk_refresh_body(*a, **kw)
            wp_case.WeaponCase.RefreshWeaponBody = hked_refresh_body

        from gclient.gameplay.uicomponents.hud_killrecord_comp import HudKillRecordComp
        if not hasattr(HudKillRecordComp, '_hk_kill_v4'):
            HudKillRecordComp._hk_kill_v4 = HudKillRecordComp.PushKillRecord
            def hked_pkr(self, info, *a, **kw):
                try:
                    my_id = mu.GetPlayerIdBySlot(mu.GetPlayerOwnSlot())
                    if info.get('caster_id') == my_id or info.get('attacker_id') == my_id:
                        cfg = get_config()
                        wid = info.get('weapon_id', 0)
                        sid = cfg.get(str(wid)) or (cfg.get("888888") if wid > 500 else None)
                        if sid:
                            sid = int(sid)
                            info['guise_id'] = sid
                            info['guise_item_id'] = sid
                            info['hud_kill_ui'] = sid
                            info['kill_num'] = info.get('kill_num', 0)
                        trigger_my_kill_effect()
                except Exception as e:
                    log_msg(f"[KILL-ERR] {e}")
                return HudKillRecordComp._hk_kill_v4(self, info, *a, **kw)
            HudKillRecordComp.PushKillRecord = hked_pkr

        # Impact/collision hooks: padrão + modo treino (shooting range)
        try:
            glb_cls = None
            try:
                from gclient.gameplay.game_logic_base import GameLogicBase as _GLB
                glb_cls = _GLB
            except:
                try:
                    from gclient.gameplay.logic_squad_fight.game_logic_squad_fight import GameLogicBase as _GLB
                    glb_cls = _GLB
                except:
                    glb_cls = None
            if glb_cls and not hasattr(glb_cls, '_hk_impact_v1'):
                glb_cls._hk_impact_v1 = glb_cls.OnSpellResult
                def hked_spell_result(self, cur_result, *a, **kw):
                    try:
                        if _looks_like_hit_event(cur_result):
                            trigger_legendary_impact_effect(cur_result)
                    except:
                        pass
                    return self._hk_impact_v1(cur_result, *a, **kw)
                glb_cls.OnSpellResult = hked_spell_result
                log_msg("[PY-LOG] Impact hook base OK")
        except Exception as e:
            log_msg(f"[PY-ERR] Impact hook base fail: {e}")

        try:
            from gclient.gameplay.logic_shootingrange.game_logic_shootingrange import GameLogicShootingRange
            if not hasattr(GameLogicShootingRange, '_hk_impact_sr_v1'):
                GameLogicShootingRange._hk_impact_sr_v1 = GameLogicShootingRange.OnSpellResult
                def hked_spell_result_sr(self, cur_result, *a, **kw):
                    try:
                        if _looks_like_hit_event(cur_result):
                            trigger_legendary_impact_effect(cur_result)
                    except:
                        pass
                    return self._hk_impact_sr_v1(cur_result, *a, **kw)
                GameLogicShootingRange.OnSpellResult = hked_spell_result_sr
                log_msg("[PY-LOG] Impact hook shootingrange OK")
        except Exception as e:
            log_msg(f"[PY-ERR] Impact hook shootingrange fail: {e}")

        # Hooks de Camera para FOV customizado
        try:
            from gclient.framework.entities.camera import Camera
            if not hasattr(Camera, '_hk_set_fov'):
                Camera._hk_set_fov = Camera.SetFov
                def hked_set_fov(self, fov, *a, **kw):
                    try:
                        cfg = get_config()
                        wf = float(cfg.get("WORLD_FOV", 0))
                        if wf > 10: fov = wf
                    except: pass
                    return self._hk_set_fov(fov, *a, **kw)
                Camera.SetFov = hked_set_fov
                
            if not hasattr(Camera, '_hk_set_aff_fov'):
                Camera._hk_set_aff_fov = Camera.SetAffiliatedFov
                def hked_set_aff_fov(self, fov, *a, **kw):
                    try:
                        cfg = get_config()
                        vf = float(cfg.get("VIEWMODEL_FOV", 0))
                        if vf > 10: fov = vf
                    except: pass
                    return self._hk_set_aff_fov(fov, *a, **kw)
                Camera.SetAffiliatedFov = hked_set_aff_fov
                log_msg("[PY-LOG] Camera FOV Hooks OK")
        except Exception as e:
            log_msg(f"[PY-ERR] Camera FOV Hook fail: {e}")

        import gclient.gameplay.logic_base.equips.weapon_case as wp_case
        if not hasattr(wp_case.WeaponCase, '_hk_reg_v2'):
            wp_case.WeaponCase._hk_reg_v2 = wp_case.WeaponCase.InitWeapon
            def hked_init_wp(self, *a, **kw):
                res = self._hk_reg_v2(*a, **kw)
                global WEAPON_REGISTRY
                if self not in WEAPON_REGISTRY: WEAPON_REGISTRY.append(self)
                return res
            wp_case.WeaponCase.InitWeapon = hked_init_wp

        from gclient.gameplay.logic_base.equips.equip_case import EquipCaseFactory
        if not hasattr(EquipCaseFactory, '_hk_create_v2'):
            EquipCaseFactory._hk_create_v2 = EquipCaseFactory.Create
            def hooked_create(wid, *args, **kwargs):
                cfg = get_config()
                KNIFE_WIDS = [33, 97, 99, 127, 137, 132, 112, 589, 584, 130, 107, 141, 86, 89, 104, 147]
                KNIFE_GUISES = [101, 331100001, 11000006, 132, 11000007, 11000014, 11000008, 11000009, 11000012, 11000015, 31000007, 11000018, 31000015, 21000010, 21000008, 11000011, 11000013, 11000016, 91000001, 91000002, 133, 51000004]
                try: n_wid = int(wid)
                except: n_wid = wid
                is_knife = n_wid in KNIFE_WIDS
                if not is_knife and len(args) > 4:
                    if args[4] in KNIFE_GUISES: is_knife = True
                if is_knife:
                    skin_id = cfg.get("888888") or cfg.get(str(n_wid)) or cfg.get("33")
                else:
                    skin_id = cfg.get(str(n_wid))
                if skin_id:
                    try: skin_id = int(skin_id)
                    except: pass
                    args_list = list(args)
                    if len(args_list) > 3: args_list[3] = skin_id 
                    if len(args_list) > 4: args_list[4] = skin_id 
                    if is_knife:
                        KNIFE_SKIN_TO_WID = {
                            11000008: 99,
                            11000009: 97,
                            11000014: 127,
                            11000016: 137,
                            11000015: 132,
                            31000007: 112,
                            11000018: 589,
                            31000015: 584,
                            21000010: 130,
                            21000008: 107,
                            91000001: 141,
                            91000002: 147,
                            11000011: 99,
                            11000013: 97,
                            11000007: 97,
                            331100001: 103,
                            11000006: 33,
                            132: 86,
                            133: 89,
                            51000004: 104,
                            11000012: 99,
                            101: 33
                        }
                        if skin_id in KNIFE_SKIN_TO_WID:
                            real_wid = KNIFE_SKIN_TO_WID[skin_id]
                            wid = real_wid
                            if len(args_list) > 2 and isinstance(args_list[2], int):
                                args_list[2] = real_wid
                            log_msg(f"[PY-LOG] Knife anim fix -> Skin: {skin_id} | WID: {real_wid}")
                    res = EquipCaseFactory._hk_create_v2(wid, *args_list, **kwargs)
                    if res: apply_evo_effects(res, skin_id)
                    return res
                return EquipCaseFactory._hk_create_v2(wid, *args, **kwargs)
            EquipCaseFactory.Create = hooked_create
    except Exception as e:
        log_msg(f"[PY-ERR] Hooks fail: {e}")

def dump_sdk():
    import os, sys, datetime
    try:
        now = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
        dump_dir = rf"C:\BloodStrikeMods\SDK_{now}"
        if not os.path.exists(dump_dir): os.makedirs(dump_dir)
        log_msg(f"[SDK] Iniciando Dump em: {dump_dir}")
        for mod_name, mod in list(sys.modules.items()):
            if not mod or not mod_name: continue
            if any(x in mod_name for x in ['gclient', 'common', 'cc', 'MAccount', 'MEngine', 'MImporter']):
                try:
                    safe_name = mod_name.replace('.', os.sep)
                    filename = os.path.join(dump_dir, f"{safe_name}.py")
                    os.makedirs(os.path.dirname(filename), exist_ok=True)
                    with open(filename, "w", encoding='utf-8') as f:
                        f.write(f'"""\nModule: {mod_name}\nDumped: {datetime.datetime.now().isoformat()}\n"""\n\n')
                        for attr_name in dir(mod):
                            if attr_name.startswith("__"): continue
                            try:
                                attr = getattr(mod, attr_name)
                                if callable(attr): f.write(f"def {attr_name}(*args, **kwargs): pass\n")
                                else: f.write(f"{attr_name} = {repr(attr)}\n")
                            except: pass
                except: pass
        log_msg(f"[SDK] Dump concluido com sucesso em {dump_dir}")
    except Exception as e:
        log_msg(f"[SDK-ERR] Falha no dump: {e}")

def _execute_and_dissolve():
    setup_skin_hooks()
    log_msg("[PY-LOG] Skin Changer hooks configured.")

if __name__ == "builtins" or __name__ == "__main__":
    _execute_and_dissolve()
)raw";

const std::string script_part5 = R"raw(
log_msg("[PY-INIT] Script part 5 loading (ESP via UDP)...")

try:
    import socket as _socket
    import struct as _struct
    import gc as _gc
    import time as _time

    _ESP_PORT = 27015
    _ESP_HOST = '127.0.0.1'
    _esp_sock = None
    _esp_tick = [0]  # contador para throttle de log

    def _init_sock():
        global _esp_sock
        try:
            _esp_sock = _socket.socket(_socket.AF_INET, _socket.SOCK_DGRAM)
            _esp_sock.setblocking(False)
            log_msg("[ESP-UDP] Socket Python OK")
            return True
        except Exception as _e:
            log_msg(f"[ESP-UDP-ERR] {_e}")
            return False

    def _get_pos(_ent):
        # Metodo 1: GetPosition() direto
        try:
            _r = _ent.GetPosition()
            if _r is not None:
                if hasattr(_r, 'x'): return (float(_r.x), float(_r.y), float(_r.z))
                return (float(_r[0]), float(_r[1]), float(_r[2]))
        except: pass
        # Metodo 2: position/pos atributos
        for _a in ['position', 'pos', 'location', '_pos', '_position']:
            try:
                _p = getattr(_ent, _a, None)
                if _p is not None:
                    if hasattr(_p, 'x'): return (float(_p.x), float(_p.y), float(_p.z))
                    if hasattr(_p, 'GetX'): return (float(_p.GetX()), float(_p.GetY()), float(_p.GetZ()))
                    return (float(_p[0]), float(_p[1]), float(_p[2]))
            except: pass
        # Metodo 3: x y z direto
        try:
            return (float(_ent.x), float(_ent.y), float(_ent.z))
        except: pass
        return None

    def _get_val(_obj, _attr, _def=0):
        try:
            _v = getattr(_obj, _attr, _def)
            if type(_v).__name__ == 'property':
                _v = _v.fget(_obj)
            if _v is None: return _def
            # Forcar conversao para numero se possivel
            if isinstance(_v, (int, float, bool)): return int(_v)
            try: return int(float(str(_v)))
            except: return _def
        except: return _def

    def _unpack(_v):
        if hasattr(_v, 'x'): return float(_v.x), float(_v.y)
        if hasattr(_v, 'GetX'): return float(_v.GetX()), float(_v.GetY())
        try: return float(_v[0]), float(_v[1])
        except: return 0.0, 0.0

    def update_esp():
        global _esp_sock
        if _esp_sock is None:
            if not _init_sock(): return

        _esp_tick[0] += 1
        _verbose = (_esp_tick[0] % 120 == 1) 
        try:
            # Pegar Camera e Space via engine
            from gclient.framework.entities.space import Space as _S
            _space = _S._instance
            if not _space: return
            
            _cam = getattr(_space, 'camera', None)
            if not _cam: return
            
            _eng_cam = getattr(_cam, 'engine_camera', None)
            if not _eng_cam: return

            # Force FOV Aggressively (Per Frame)
            try:
                _agg_cfg = get_config()
                _wf = float(_agg_cfg.get("WORLD_FOV", 0))
                _vf = float(_agg_cfg.get("VIEWMODEL_FOV", 0))
                if _wf > 10:
                    if hasattr(_eng_cam, "SetFov"): _eng_cam.SetFov(_wf)
                    elif hasattr(_eng_cam, "fov"): _eng_cam.fov = _wf
                if _vf > 10:
                    if hasattr(_eng_cam, "SetAffiliatedFov"): _eng_cam.SetAffiliatedFov(_vf)
                    if hasattr(_cam, "placer") and hasattr(_cam.placer, "SetAffiliatedFov"):
                        _cam.placer.SetAffiliatedFov(_vf)
            except: pass

            # Tenta pegar resolucao
            _win_w = _win_h = 1080.0
            try:
                from gclient.framework.ui.ui_director import UIDirector as _U
                _sz = _U.instance().GetWindowSize()
                _win_w, _win_h = float(_sz.width), float(_sz.height)
            except: pass

            # Entidades
            # Entidades (Cache de 200ms)
            _now = _time.time()
            if not hasattr(update_esp, '_last_ent_scan'): update_esp._last_ent_scan = 0
            if _now - update_esp._last_ent_scan > 0.2:
                update_esp._last_ent_scan = _now
                _ents = []
                try:
                    from gclient.framework.entities.space import Space as _Sp
                    _sp = getattr(_Sp, '_instance', None)
                    if _sp:
                        for _t in ["CombatAvatar", "PlayerCombatAvatar"]:
                            _res = _sp.GetEntitiesByType(_t)
                            if _res:
                                if isinstance(_res, dict): _ents.extend(_res.values())
                                else: _ents.extend(_res)
                    update_esp._cached_ents = _ents
                except: pass
            else:
                _ents = getattr(update_esp, '_cached_ents', [])

            import time
            _now = time.time()
            # 70Hz - Reduzido o throttle de 200Hz para otimizar o FPS
            if _now - getattr(update_esp, '_last_update', 0) < 0.014: return
            update_esp._last_update = _now
            if not _ents:
                # GC Scan ultra throttled (5.0s)
                if _now - getattr(update_esp, '_last_gc_scan', 0) > 5.0:
                    update_esp._last_gc_scan = _now
                    try:
                        for _o in _gc.get_objects():
                            if getattr(_o, 'IsCombatAvatar', False):
                                _ents.append(_o)
                        update_esp._cached_ents = _ents
                    except: pass
            
            _unique_ents = []
            _seen = set()
            for _e in _ents:
                try:
                    _uid = id(_e)
                    if _uid not in _seen:
                        _unique_ents.append(_e)
                        _seen.add(_uid)
                except: continue
            _ents = _unique_ents

            if _verbose:
                log_msg(f"[ESP-DBG] Entidades:{len(_ents)} tick:{_esp_tick[0]}")

            _players = []
            _final_pkts = []
            _pos_ok = 0
            _pos_fail = 0

            # Pegar posicao do local player para calcular distancia
            _lp_pos = None
            _lp = None
            _lp_team = -1
            try:
                _lp = _dir.GetMainPlayer()
                if _lp:
                    _lp_pos = _get_pos(_lp)
                    _lp_team = int(_get_val(_lp, 'team_id', -1))
            except: pass

            _do_skel = get_config().get('skeleton_esp', False)
            for _ent in _ents:
                if len(_players) >= 50: break 
                try:
                    if isinstance(_ent, str) or type(_ent) is type: continue
                    
                    # if getattr(_ent, 'IsPlayerCombatAvatar', False): continue
                    if _lp and _ent is _lp: continue

                    # Filtro de vida e estado (SAUDAVEL)
                    _hp = int(_get_val(_ent, 'hp', 100))
                    if _hp <= 0: continue
                    if _get_val(_ent, 'is_dead', False): continue

                    # Filtro de time (Removido para testes, mostra aliados tambem)
                    _tm = int(_get_val(_ent, 'team_id', 0))
                    # if _lp_team != -1 and _tm == _lp_team: continue

                    _pos = _get_pos(_ent)
                    if not _pos:
                        _pos_fail += 1
                        continue

                    # Calcular distancia
                    _dist = 0
                    if _lp_pos:
                        _dist = ((_pos[0]-_lp_pos[0])**2 + (_pos[1]-_lp_pos[1])**2 + (_pos[2]-_lp_pos[2])**2)**0.5
                    
                    # Nao limitar distancia no Python, o C++ ja filtra pelo g_ESPConfig.max_dist
                    # if _dist > 200: continue

                    _pos_ok += 1
                    
                    # Cabeca com offset fixo (Mais rapido que GetBoneWorldPosition)
                    _head3 = (_pos[0], _pos[1] + 1.8, _pos[2])
                    
                    try:
                        import MType as _MT
                        _fw_raw = _eng_cam.GetScreenPointFromWorldPoint(_MT.Vector3(*_pos))
                        _hw_raw = _eng_cam.GetScreenPointFromWorldPoint(_MT.Vector3(*_head3))
                        if _fw_raw.z <= 0 or _hw_raw.z <= 0: continue
                        _fx, _fy = _fw_raw.x, _fw_raw.y
                        _hx, _hy = _hw_raw.x, _hw_raw.y
                    except: continue

                    # Validar coordenadas
                    if _fx < -1000 or _fx > 5000 or _fy < -1000 or _fy > 5000: continue

                    _hp = int(_get_val(_ent, 'hp', 100))
                    _tm = int(_get_val(_ent, 'team_id', 0))
                    _nm = str(getattr(_ent, 'name', '') or getattr(_ent, 'player_name', 'Enemy'))
                    
                    _bone_data = [0.0] * 40 # 20 bones * (x,y)
                    if _do_skel:
                        # Hierarquia: 0:Head, 1:Neck, 2:Chest, 3:Spine, 4:Pelvis, 5:L_Shoulder, 6:L_UpperArm, 7:L_Forearm, 8:L_Hand...
                        _base_bones = ["Head", "Neck", "Spine1", "Spine", "Pelvis", 
                                      "L Shoulder", "L UpperArm", "L Forearm", "L Hand",
                                      "R Shoulder", "R UpperArm", "R Forearm", "R Hand",
                                      "L Thigh", "L Calf", "L Foot",
                                      "R Thigh", "R Calf", "R Foot", "Root"] 
                        _m = getattr(_ent, 'avatar_model', None) or getattr(_ent, 'model', None)
                        if _m:
                            _root_pos = None
                            for _p in ["biped ", "Bip001 ", ""]:
                                try:
                                    _root_pos = _m.GetBoneWorldPosition(_p + "Root")
                                    if _root_pos: break
                                except: pass
                            
                            _found_cnt = 0
                            for _idx, _base_bn in enumerate(_base_bones):
                                if _idx >= 20: break
                                _bp = None
                                # Lista de nomes alternativos para ossos problematicos
                                _alts = [_base_bn]
                                if "Shoulder" in _base_bn: _alts.append(_base_bn.replace("Shoulder", "Clavicle"))
                                if "Spine1" in _base_bn: _alts.append("Chest")
                                
                                for _bn_to_try in _alts:
                                    for _prefix in ["biped ", "Bip001 ", ""]:
                                        try:
                                            _bp = _m.GetBoneWorldPosition(_prefix + _bn_to_try)
                                            if _bp:
                                                _is_origin = (abs(_bp.x) < 0.001 and abs(_bp.y) < 0.001)
                                                _is_at_root = _root_pos and (abs(_bp.x - _root_pos.x) < 0.01 and abs(_bp.z - _root_pos.z) < 0.01)
                                                if not (_is_origin or _is_at_root): break
                                                else: _bp = None
                                        except: pass
                                    if _bp: break
                                
                                if _bp:
                                    try:
                                        _bpw = _eng_cam.GetScreenPointFromWorldPoint(_MT.Vector3(_bp.x, _bp.y, _bp.z))
                                        if _bpw.z > 0:
                                            _bone_data[_idx*2] = _bpw.x
                                            _bone_data[_idx*2+1] = _bpw.y
                                            _found_cnt += 1
                                    except: pass
                            
                    _nb = _nm.encode('utf-8')[:31].ljust(32, b'\x00')
                    
                    # Pack: I f f f f i i 32s 40f (220 bytes total)
                    _pkt = _struct.pack('Iffffii32s', 1, _hx, _hy, _fx, _fy, _hp, _tm, _nb)
                    _pkt += _struct.pack('40f', *_bone_data)
                    _players.append((_dist, _pkt, _pos))

                except Exception as _ex:
                    if _verbose: log_msg(f"[ESP-ENT-ERR] {_ex}")

            # Ordenar por distancia (mais perto primeiro)
            _players.sort(key=lambda x: x[0])
            
            # Pack & Send
            for _d, _pkt, _xyz in _players:
                _final_pkts.append(_pkt)
                if len(_final_pkts) >= 40: break

            if _verbose:
                log_msg(f"[ESP-DBG] ok:{_pos_ok} fail:{_pos_fail} proj:{len(_final_pkts)}")

            # Enviar UDP
            _cnt = len(_final_pkts)
            _pkt = _struct.pack('I', _cnt) + b''.join(_final_pkts)
            _esp_sock.sendto(_pkt, (_ESP_HOST, _ESP_PORT))

            if _verbose and _cnt > 0:
                log_msg(f"[ESP-UDP] Enviado {_cnt} alvos")

        except Exception as _e:
            log_msg(f"[ESP-FATAL] {_e}")

    _init_sock()
    log_msg("[ESP] update_esp UDP registrada OK")

except Exception as _init_err:
    log_msg(f"[ESP-INIT-ERR] {_init_err}")
)raw";




const std::string script_part6 = R"raw(
log_msg("[PY-INIT] Script part 6 loading (Combat/Misc)...")

def setup_combat_hooks():
    try:
        from gclient.gameplay.logic_base.entities.combat_avatar import CombatAvatar

        # Hook Recoil
        if not hasattr(CombatAvatar, '_hk_recoil'):
            CombatAvatar._hk_recoil = CombatAvatar.DealRecoilDataByTalent
            def hked_recoil(self, is_real_ads, shoot_idx, real_recoil_data):
                cfg = get_config()
                if cfg.get('no_recoil'):
                    return
                return self._hk_recoil(is_real_ads, shoot_idx, real_recoil_data)
            CombatAvatar.DealRecoilDataByTalent = hked_recoil

        # Hook Scatter (Spread)
        if not hasattr(CombatAvatar, '_hk_scatter'):
            CombatAvatar._hk_scatter = CombatAvatar.DealScatterOffsetByTalent
            def hked_scatter(self, scatter_offset):
                cfg = get_config()
                if cfg.get('no_spread'):
                    try:
                        scatter_offset.x = 0
                        scatter_offset.y = 0
                    except: pass
                    return
                return self._hk_scatter(scatter_offset)
            CombatAvatar.DealScatterOffsetByTalent = hked_scatter

    except Exception as e:
        log_msg(f"[Combat-ERR] {e}")

def update_misc():
    try:
        cfg = get_config()
        
        # 1. FOV Sync
        fov = cfg.get('fov', 75)
        import GlobalData
        if hasattr(GlobalData, 'scene_view_fov'):
            GlobalData.scene_view_fov = fov
            GlobalData.scene_view_fov_show = fov
            
        # 2. Character Skin Persistent Tick (from char_script.h)
        if "_cs_tick" in globals():
            _cs_tick()
            
        # 3. Deferred Vault hooks
        if '_install_callserver_hook' in globals():
            try:
                if globals()['_install_callserver_hook']():
                    del globals()['_install_callserver_hook']
            except: pass
            
    except: pass

if __name__ == "builtins" or __name__ == "__main__":
    setup_combat_hooks()
)raw";

const std::string script_part7 = R"raw(
import sys
import time
import functools
import traceback
import random
import inspect
import types

# ==============================================================================
# FOX'S STANDALONE DEATH EFFECT DEBUGGER 
# ==============================================================================

DEBUG_LOG = r'C:\bs_death_debug.txt'

def log(msg):
    try:
        with open(DEBUG_LOG, 'a') as f:
            f.write(f'[{time.strftime("%H:%M:%S")}] {msg}\n')
    except: pass

def represent(obj, detailed=True):
    cls = type(obj)
    if isinstance(obj, type):
        if obj.__module__ != 'builtins': return f"{obj.__module__}.{obj.__qualname__}"
    else:
        if getattr(obj, '__module__', 'builtins') != 'builtins' and cls.__repr__ == object.__repr__:
            return f"{(getattr(cls, '__module__', '') + '.') if detailed else ''}{cls.__name__}({hex(id(obj))})"
    try: return repr(obj)
    except: return f"{(getattr(cls, '__module__', '') + '.') if detailed else ''}{cls.__name__}({hex(id(obj))})"

def irepr(*args, **kwargs):
    sargs = ([represent(args[0], False)] + [represent(a) for a in args[1:]]) if args else []
    return ', '.join(sargs + [f"{k}={represent(v)}" for k, v in kwargs.items()])

def HOOK(clazz, bLog=True, _name=None):
    def decorator(func, _name=_name):
        name = func.__name__
        _name = _name or '_' + name
        original = getattr(clazz, name)
        setattr(clazz, _name, original)
        @functools.wraps(original)
        def wrapper(*args, **kwargs):
            try:
                if bLog: log(f"ENTR: {clazz.__name__}.{name}({irepr(*args, **kwargs)})")
                result = func(*args, **kwargs)
                if bLog: log(f"EXIT: {clazz.__name__}.{name} -> {represent(result)}")
                return result
            except Exception as e: 
                log(f"ERROR in {clazz.__name__}.{name}:\n{traceback.format_exc()}")
                return getattr(clazz, _name)(*args, **kwargs)
        setattr(clazz, name, wrapper)
        return func
    return decorator

# ------------------------------------------------------------------------------
# INITIALIZATION
# ------------------------------------------------------------------------------
try:
    with open(DEBUG_LOG, 'w') as f:
        f.write(f"--- DEATH EFFECT DEBUG SESSION (STANDALONE): {time.ctime()} ---\n")
except: pass

try:
    from gclient.gameplay.logic_base.equips.equip_case import EquipCaseFactory
    from gclient.gamesystem.uigunsmith.gunsmith_diy_window import GunSmithDiyWindow
    from gclient.gameplay.logic_base.models.avatar_model import AvatarModel
    from gclient.util.gun_upgrade_util import GunUpgradeDataMgr
    
    log("[SYSTEM] Game modules found. Applying standalone hooks...")

    # --- Hook 1: Skin Changer (AR97 ONLY) ---
    @HOOK(EquipCaseFactory, bLog=False)
    def Create(wid_or_cls, *args, **kwargs):
        args = list(args)
        
        # Determine actual wid. If wid_or_cls is the class, args[0] is the real wid.
        try:
            real_wid = int(wid_or_cls)
            is_cls = False
        except:
            real_wid = int(args[0]) if args else 0
            is_cls = True

        # Apply skin only for AR97 (wid == 93)
        if real_wid == 93:
            # If is_cls is True, args[0] is wid, args[1] is arg1, args[2] is arg2, args[3] is arg3, args[4] is guise_id.
            # If is_cls is False, args[0] is arg1, args[1] is arg2, args[2] is arg3, args[3] is guise_id.
            guise_idx = 4 if is_cls else 3
            if len(args) > guise_idx:
                args[guise_idx] = 2711990172
                log(f"[SKIN] Applied Anniversary LV5 (2711990172) to AR97")
            else:
                log(f"[SKIN-DEBUG] AR97 creation missing guise arg! args={args}, kwargs={kwargs}")

        return EquipCaseFactory._Create(wid_or_cls, *args, **kwargs)

    # --- Hook 2: Gunsmith Stability ---
    @HOOK(GunSmithDiyWindow, bLog=False)
    def ChangeGunGuise(self, *_, **__):
        return self._ChangeGunGuise(*_, **__)

    # --- Hook 3: Death Effect Entry Point ---
    @HOOK(AvatarModel, bLog=True)
    def PlaySkinDeadAnimAndEffect(self, info, *args, **kwargs):
        log(f"[DEATH-DEBUG] PlaySkinDeadAnimAndEffect Intercepted.")
        
        target_guise_id = None
        
        # 1. Find the weapon case that got the kill to get its current skin
        try:
            from gclient.framework.entities.space import Space
            sp = getattr(Space, '_instance', None)
            if sp and sp.owner and sp.owner.combat_avatar:
                ca = sp.owner.combat_avatar
                wguid = info.get('weapon_guid') if isinstance(info, dict) else None
                if wguid and hasattr(ca, 'GetWeaponCase'):
                    wc = ca.GetWeaponCase(wguid)
                    if wc:
                        target_guise_id = getattr(wc, 'guise_id', None)
                        log(f"[DEATH-DEBUG] Found weapon case for kill! guise_id={target_guise_id}")
        except Exception as e:
            log(f"[DEATH-DEBUG] Error finding weapon case: {e}")

        # 2. Inject the specific skin into the kill packet if it's a custom skin
        if target_guise_id and target_guise_id != 0:
            try:
                owner = getattr(self, 'owner', None)
                if owner and hasattr(owner, 'final_kill_info'):
                    import _pickle as cPickle
                    raw_fki = owner.final_kill_info
                    if raw_fki:
                        fki = cPickle.loads(raw_fki)
                        
                        fki['guise_item_id'] = target_guise_id
                        fki['guise_template_id'] = target_guise_id  # Force this to avoid KeyError: None
                        fki.pop('kill_team_guise_item_id', None)
                        fki['kill_effect'] = True 
                        
                        owner.final_kill_info = cPickle.dumps(fki)
                        log(f"[DEATH-DEBUG] Spoofed final_kill_info with dynamic guise_id={target_guise_id}")
            except Exception as e:
                log(f"[DEATH-DEBUG] Error spoofing final_kill_info: {e}")

            # Ensure the feature is active locally
            try:
                from gclient.data import item_feature_data
                if hasattr(item_feature_data, 'data'):
                    if target_guise_id not in item_feature_data.data:
                        item_feature_data.data[target_guise_id] = {}
                    item_feature_data.data[target_guise_id]['kill_effect'] = True
            except: pass

            # Ensure the template exists to avoid KeyError
            try:
                from gclient.data import gun_skin_template_data
                if hasattr(gun_skin_template_data, 'data'):
                    if target_guise_id not in gun_skin_template_data.data:
                        gun_skin_template_data.data[target_guise_id] = {
                            'dlc_id': None,
                            'kill_fx': True,
                            'die_action_attach_model_id': None,
                            'die_action_attach_model_time': 0.0,
                            'die_action_disappear_time': 0.0,
                            'SpecialDieActionPose': None
                        }
            except: pass

            if isinstance(info, dict):
                info['guise_item_id'] = target_guise_id

        # Execute original 
        return self._PlaySkinDeadAnimAndEffect(info, *args, **kwargs)

    # --- Hook 4: Death Effect Render Point ---
    @HOOK(AvatarModel, bLog=True)
    def PlaySkinDeadEffect(self, sfx_info, material, time_offset, info, *args, **kwargs):
        log(f"[DEATH-DEBUG] PlaySkinDeadEffect Triggered!!!")
        log(f"  - sfx_info: {sfx_info}")
        log(f"  - material: {material}")
        log(f"  - time_offset: {time_offset}")
        return self._PlaySkinDeadEffect(sfx_info, material, time_offset, info, *args, **kwargs)

    log("[SYSTEM] Standalone hooks applied successfully. Waiting for kills...")

except Exception as e:
    log(f"CRITICAL ERROR: {traceback.format_exc()}")
)raw";

const std::string script_part8 = R"raw(
log_msg("[PY-INIT] Script part 8 loading...")
try:
    def setup_vault_unlocker():
        log_msg("[VAULT] Entering setup...")
        try:
            import gclient.data.lobby_item_data
            import gclient.data.gun_skin_template_data
            import gclient.util.gun_skin_util
            from gclient.util.gun_skin_util import IHallItem
            log_msg("[VAULT] Data modules imported successfully")
        except Exception as e:
            log_msg(f"[VAULT-ERR] Import Failed: {e}")
            import traceback
            log_msg(traceback.format_exc())
            return

        try:
            lobby_data = gclient.data.lobby_item_data
            template_data = gclient.data.gun_skin_template_data
            LobbyData = lobby_data.data
            GunSkinTemplateData = template_data.data

            GUN_SKIN_ITEM_TYPES = {110, 120, 130, 140, 150, 160, 170}
            GUN_GUISE_ITEM_TYPES = {510, 520, 530, 540, 550, 560, 570, 580, 590}

            GunIdToSkinItemIds = {}
            GunIdToGuiseItemIds = {}
            TemplateIdToItemId = {}
            ItemIdToTemplateId = {}
            TemplateIdToSubType = {}

            log_msg("[VAULT] Processing LobbyData...")
            for item_id, item_info in LobbyData.items():
                try:
                    sub_type = item_info.get('sub_type', 0)
                    template_id = 0
                    if sub_type in GUN_SKIN_ITEM_TYPES:
                        skin_info = item_info.get('skin')
                        if skin_info: template_id = skin_info.get('template_id')
                    elif sub_type in GUN_GUISE_ITEM_TYPES:
                        guise_info = item_info.get('guise')
                        if guise_info: template_id = guise_info.get('template_id')
                    
                    if template_id:
                        tid = int(template_id)
                        TemplateIdToItemId[tid] = item_id
                        ItemIdToTemplateId[item_id] = tid
                        TemplateIdToSubType[tid] = sub_type
                except: continue
            
            log_msg(f"[VAULT] Mapped {len(ItemIdToTemplateId)} items to templates")

            dump_skins = []
            
            for template_id, template_info in GunSkinTemplateData.items():
                try:
                    gun_id = template_info.get('gun_id')
                    if gun_id:
                        # Para o sistema de Vault
                        sub_type = 0
                        if template_id in TemplateIdToItemId:
                            item_id = TemplateIdToItemId[template_id]
                            sub_type = TemplateIdToSubType.get(template_id, 0)
                            if sub_type in GUN_SKIN_ITEM_TYPES:
                                if gun_id not in GunIdToSkinItemIds: GunIdToSkinItemIds[gun_id] = set()
                                GunIdToSkinItemIds[gun_id].add(item_id)
                            elif sub_type in GUN_GUISE_ITEM_TYPES:
                                if gun_id not in GunIdToGuiseItemIds: GunIdToGuiseItemIds[gun_id] = set()
                                GunIdToGuiseItemIds[gun_id].add(item_id)
                        
                        # Organização do Dump (APENAS SKINS REAIS)
                        # Só adicionamos se o tipo for explicitamente de Skin (110-170)
                        if sub_type in GUN_SKIN_ITEM_TYPES:
                            s_name = template_info.get('name', 'Skin')
                            w_name = 'Arma'
                            if gun_id in WEAPON_DATA: w_name = WEAPON_DATA[gun_id].get('name', 'Arma')
                            line = f"WID:{gun_id} | ID:{template_id} | {w_name} -> {s_name}"
                            dump_skins.append(line)
                except: continue

            try:
                with open('skin_dump.txt', 'w', encoding='utf-8') as f:
                    f.write("\n".join(sorted(dump_skins)))
                log_msg(f"[VAULT] Dump de Skins ({len(dump_skins)} itens) salvo.")
            except: pass

            OrigGetAllGunSkins = gclient.util.gun_skin_util.GetAllGunSkinItemList
            OrigGetWarehouseGunGuises = gclient.util.gun_skin_util.GetWarehouseGunGuiseItemList
            ParsedSkinGuids = {}
            ParsedGuiseGuids = {}
            GuidToTemplateId = {}

            def parse_real_guids_from_skins(gun_id):
                try:
                    original_items = OrigGetAllGunSkins(gun_id, include_mall=True, need_random=True, include_locked=True)
                    for item in original_items:
                        if hasattr(item, 'guid') and item.guid:
                            tid = ItemIdToTemplateId.get(item.item_id)
                            if tid: GuidToTemplateId[item.guid] = tid
                    return {item.item_id: item.guid for item in original_items if hasattr(item, 'guid') and item.guid}
                except: return {}

            def make_real_hall_item(item_id, guid_cache):
                item = IHallItem()
                item.item_id = item_id
                item.expire_time = 0
                if item_id in guid_cache:
                    item.guid = guid_cache[item_id]
                else:
                    import random, string
                    if guid_cache:
                        template_guid = list(guid_cache.values())[0]
                        new_suffix = ''.join(random.choice(string.ascii_letters + string.digits) for _ in range(4))
                        item.guid = template_guid[:-4] + new_suffix
                    else:
                        item.guid = ''.join(random.choice(string.ascii_letters + string.digits) for _ in range(16))
                
                # Mapeia o GUID gerado/carregado para o Template ID para podermos interceptar no ArmGun
                tid = ItemIdToTemplateId.get(item_id)
                if tid: GuidToTemplateId[item.guid] = tid
                return item

            def _LocalGetAllGunSkins(gun_id, include_mall=False, need_random=True, include_locked=True):
                is_on = get_config().get('unlock_all', False)
                if not is_on: return OrigGetAllGunSkins(gun_id, include_mall, need_random, include_locked)
                Items = []
                skin_guids = parse_real_guids_from_skins(gun_id)
                if gun_id in GunIdToSkinItemIds:
                    for ItemId in sorted(GunIdToSkinItemIds[gun_id]):
                        Items.append(make_real_hall_item(ItemId, skin_guids))
                return Items

            def _LocalGetWarehouseGunGuises(gun_id, need_random=True):
                is_on = get_config().get('unlock_all', False)
                if not is_on: return OrigGetWarehouseGunGuises(gun_id, need_random)
                Items = []
                guise_guids = {item.item_id: item.guid for item in OrigGetWarehouseGunGuises(gun_id, need_random) if hasattr(item, 'guid') and item.guid}
                if gun_id in GunIdToGuiseItemIds:
                    for ItemId in sorted(GunIdToGuiseItemIds[gun_id]):
                        Items.append(make_real_hall_item(ItemId, guise_guids))
                return Items

            gclient.util.gun_skin_util.GetAllGunSkinItemList = _LocalGetAllGunSkins
            gclient.util.gun_skin_util.GetWarehouseGunGuiseItemList = _LocalGetWarehouseGunGuises

            _orig_check = gclient.util.gun_skin_util.CheckGunSkinOwned
            gclient.util.gun_skin_util.CheckGunSkinOwned = lambda item_id: True if get_config().get('unlock_all', False) else _orig_check(item_id)
            
            # Hookar outras verificações de posse para remover cadeados da UI
            if hasattr(gclient.util.gun_skin_util, 'CheckGunSkinUnlocked'):
                gclient.util.gun_skin_util.CheckGunSkinUnlocked = lambda item_id: True if get_config().get('unlock_all', False) else True
            
            if hasattr(gclient.util.gun_skin_util, 'CheckGunGuiseOwned'):
                gclient.util.gun_skin_util.CheckGunGuiseOwned = lambda item_id: True if get_config().get('unlock_all', False) else True

            # Forçar a skin selecionada na UI para ser a nossa
            def _LocalGetSelectedSkinId(gun_id):
                cfg = get_config()
                # Tenta achar o WID para esse gun_id
                target_wid = str(gun_id)
                for wid, info in WEAPON_DATA.items():
                    if gun_id == wid or str(gun_id) == str(wid):
                        target_wid = str(wid)
                        break
                
                sid = cfg.get(target_wid)
                if sid: return int(sid)
                return 0 # Deixa o jogo decidir o padrão se não tivermos skin salva

            if hasattr(gclient.util.gun_skin_util, 'GetSelectedSkinId'):
                gclient.util.gun_skin_util.GetSelectedSkinId = _LocalGetSelectedSkinId

            # Hookar a Fonte da Verdade: O ID que o jogo usa para TUDO (Modelo e UI)
            _orig_get_tid = getattr(gclient.util.gun_skin_util, 'GetGunSkinTemplateId', None)
            def _LocalGetGunSkinTemplateId(gun_id):
                cfg = get_config()
                # Tradução de gun_id para WID
                target_wid = str(gun_id)
                for wid, info in WEAPON_DATA.items():
                    if gun_id == wid or str(gun_id) == str(wid):
                        target_wid = str(wid)
                        break
                
                sid = cfg.get(target_wid)
                if sid: return int(sid)
                return _orig_get_tid(gun_id) if _orig_get_tid else 0

            gclient.util.gun_skin_util.GetGunSkinTemplateId = _LocalGetGunSkinTemplateId

)raw";

const std::string script_part9 = R"raw(
            def try_install_lobby_hook():
                try:
                    import gclient.framework.entities.avatar as av_mod
                    if hasattr(av_mod, 'PlayerAvatar'):
                        cls = av_mod.PlayerAvatar
                        # 1. Hook no SetShowWeapon (Intercepta a ordem do servidor)
                        if hasattr(cls, 'SetShowWeapon') and not hasattr(cls, '_hk_SetShow'):
                            _orig_set = cls.SetShowWeapon
                            def _HkSetShow(self, gun_id, *args, **kwargs):
                                cfg = get_config()
                                sid = cfg.get(str(gun_id))
                                if sid: 
                                    log_msg(f"[LOBBY-SET] Forçando Skin {sid} para WID {gun_id}")
                                    for attr in ["skin_id", "WeaponSkinID", "cur_weapon_skin_id", "show_weapon_skin_id"]:
                                        try: setattr(self, attr, int(sid))
                                        except: pass
                                return _orig_set(self, gun_id, *args, **kwargs)
                            cls.SetShowWeapon = _HkSetShow
                            cls._hk_SetShow = True

                        # 2. Hook no callback interno de atualização (Garante persistência visual)
                        if hasattr(cls, '_on_set_show_weapon') and not hasattr(cls, '_hk_OnSet'):
                            _orig_on = cls._on_set_show_weapon
                            def _HkOnSet(self, old):
                                cfg = get_config()
                                wid = getattr(self, "show_weapon", 0)
                                if isinstance(wid, (list, tuple)): wid = wid[0] if wid else 0
                                sid = cfg.get(str(wid))
                                if sid:
                                    for attr in ["skin_id", "WeaponSkinID", "cur_weapon_skin_id", "show_weapon_skin_id"]:
                                        try: setattr(self, attr, int(sid))
                                        except: pass
                                res = _orig_on(self, old)
                                if sid:
                                    log_msg(f"[LOBBY-ONSET] Skin {sid} aplicada no PlayerAvatar")
                                    model = getattr(self, "model", None)
                                    if model:
                                        try: model.ChangeWeaponSkinId(int(sid))
                                        except: pass
                                return res
                            cls._on_set_show_weapon = _HkOnSet
                            cls._hk_OnSet = True
                        log_msg("[VAULT-HOOK] PlayerAvatar Hooks OK")

                    # Backup: Hooks de componentes
                    import gclient.framework.entities.avatarmembers.cimp_space as space_mod
                    if hasattr(space_mod, 'PlayerAvatar') and not hasattr(space_mod.PlayerAvatar, '_hk_Arm'):
                        _orig_skin = space_mod.PlayerAvatar.ArmGunSkin
                        def _HkArmSkin(self, gun_id, skin_guid, *args, **kwargs):
                            cfg = get_config()
                            sid = cfg.get(str(gun_id))
                            if sid: skin_guid = str(sid)
                            return _orig_skin(self, gun_id, skin_guid, *args, **kwargs)
                        space_mod.PlayerAvatar.ArmGunSkin = _HkArmSkin
                        space_mod.PlayerAvatar._hk_Arm = True
                except: pass

            # Tenta instalar o hook no início
            try_install_lobby_hook()

            def install_class_hooks():
                try:
                    import sys
                    # Hook WeaponCase (Logica de Negocio da Arma)
                    wc_mod = sys.modules.get('gclient.gameplay.logic_base.equips.weapon_case')
                    if wc_mod and hasattr(wc_mod, 'WeaponCase'):
                        cls = wc_mod.WeaponCase
                        if not hasattr(cls, '_hk_RefreshWeaponBody'):
                            cls._hk_RefreshWeaponBody = cls.RefreshWeaponBody
                            def _RefreshWeaponBody(self, body):
                                if get_config().get('unlock_all'):
                                    wid = getattr(self, 'gun_id', None)
                                    if wid:
                                        custom = get_config().get(str(wid))
                                        if custom and getattr(self, 'skin_id', 0) != custom:
                                            self.skin_id = custom
                                return self._hk_RefreshWeaponBody(body)
                            cls.RefreshWeaponBody = _RefreshWeaponBody

                        if not hasattr(cls, '_hk_ChangeWeaponSkin'):
                            cls._hk_ChangeWeaponSkin = cls.ChangeWeaponSkin
                            def _ChangeWeaponSkin(self, skin_id, data_changed=True, force_refresh=False):
                                if get_config().get('unlock_all'):
                                    wid = getattr(self, 'gun_id', None)
                                    if wid:
                                        custom = get_config().get(str(wid))
                                        if custom: skin_id = custom
                                return self._hk_ChangeWeaponSkin(skin_id, data_changed, force_refresh)
                            cls.ChangeWeaponSkin = _ChangeWeaponSkin
                    
                    # Hook WeaponModel (Logica Visual/3D da Arma)
                    wm_mod = sys.modules.get('gclient.gameplay.logic_base.models.weapon_model')
                    if wm_mod and hasattr(wm_mod, 'WeaponModel'):
                        cls = wm_mod.WeaponModel
                        if not hasattr(cls, '_hk_LoadModelSkin'):
                            cls._hk_LoadModelSkin = cls.LoadModelSkin
                            def _LoadModelSkin(self, skin_id, is_init=False, start_load=False):
                                if get_config().get('unlock_all'):
                                    # Tenta achar WID
                                    wid = getattr(self, 'gun_id', None)
                                    if not wid:
                                        owner = getattr(self, 'owner', None)
                                        if owner: wid = getattr(owner, 'gun_id', None)
                                    if wid:
                                        custom = get_config().get(str(wid))
                                        if custom: skin_id = custom
                                return self._hk_LoadModelSkin(skin_id, is_init, start_load)
                            cls.LoadModelSkin = _LoadModelSkin
                    
                    log_msg("[VAULT] Class Persistence Hooks Applied")
                    return True
                except: return False

            # Tenta instalar periodicamente ate o jogo carregar
            def periodic_install():
                done_c = install_callserver_hook()
                done_p = install_class_hooks()
                if (not done_c or not done_p) and hasattr(builtins.genv, 'timer'):
                    builtins.genv.timer.add_timer(2.0, periodic_install)
            
            periodic_install()

            def install_callserver_hook():
                try:
                    import builtins
                    avatar = getattr(builtins.genv, 'avatar', None)
                    if avatar and hasattr(avatar, 'CallServer') and not hasattr(avatar, '_hk_CallServer'):
                        avatar._hk_CallServer = avatar.CallServer
                        def _LocalCallServer(method, *args, **kwargs):
                            # LOG DE DESCOBERTA: Vamos ver TUDO que o Cofre chama
                            if method not in ['UpdatePing', 'HeartBeat', 'UpdateClientLog']:
                                log_msg(f"[CALL-DEBUG] Method: {method} Args: {args}")

                            is_on = get_config().get('unlock_all', False)
                            
                            # INTERCEPTAR ARMGUN e SETSHOWWEAPON
                            if is_on and method in ['ArmGun', 'SetShowWeapon', 'EquipGunSkin', 'EquipGunGuise']:
                                try:
                                    gun_id = args[0] if len(args) > 0 else 0
                                    target_wid = str(gun_id)
                                    
                                    if method == 'ArmGun' and len(args) >= 3:
                                        guid = args[2]
                                        if guid in GuidToTemplateId:
                                            actual_tid = GuidToTemplateId[guid]
                                            target_wid = str(actual_tid // 10000000)
                                            log_msg(f"[VAULT-APPLY] Method:{method} WID:{target_wid} SkinID:{actual_tid}")
                                            update_config_values({target_wid: actual_tid})
                                    
                                    elif method == 'SetShowWeapon':
                                        if len(args) >= 2:
                                            update_config_values({str(gun_id): args[1]})

                                    elif method in ['EquipGunSkin', 'EquipGunGuise'] and len(args) >= 2:
                                        actual_tid = ItemIdToTemplateId.get(args[1], args[1])
                                        update_config_values({str(gun_id): actual_tid})
                                    
                                    force_apply_now()
                                    try:
                                        if hasattr(builtins.genv, 'timer'):
                                            builtins.genv.timer.add_timer(0.3, force_apply_now)
                                    except: pass

                                    # Retorna sucesso para a UI (Botão fica cinza)
                                    return {'result': 1, 'msg': 'success'}
                                except Exception as e:
                                    log_msg(f"[VAULT-ERR] {e}")
                            
                            return avatar._hk_CallServer(method, *args, **kwargs)
                        avatar.CallServer = _LocalCallServer
                        log_msg("[VAULT] CallServer hook applied")
                        return True
                except Exception as e:
                    log_msg(f"[VAULT-ERR] CallServer Hook Failed: {e}")
                return False

            log_msg("[VAULT] Vault Unlocker successfully initialized!")

        except Exception as e:
            import traceback
            log_msg(f"[VAULT-FATAL-INNER] {e}\n{traceback.format_exc()}")

    setup_vault_unlocker()

except Exception as e:
    import traceback
    log_msg(f"[VAULT-FATAL-OUTER] {e}\n{traceback.format_exc()}")
)raw";

const std::string loader_script = script_part1 + script_part2 + script_part3 + script_part4 + script_part5 + script_part6 + script_part7 + script_part8 + script_part9;
