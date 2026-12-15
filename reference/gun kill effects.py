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
    def Create(wid, *args, **kwargs):
        args = list(args)
        
        # Apply skin only for AR97 (wid == 93)
        if wid == 93:
            if len(args) > 4:
                args[4] = 2711990172
                log(f"[SKIN] Applied Anniversary LV5 (2711990172) to AR97")
            else:
                log(f"[SKIN-DEBUG] AR97 creation missing guise arg! args={args}, kwargs={kwargs}")

        return EquipCaseFactory._Create(wid, *args, **kwargs)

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
