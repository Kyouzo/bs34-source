// =============================================================================

auto _CS_PART1 = _(R"PYTHON(
import sys, gc, time, os

# ── State ────────────────────────────────────────────────────────────────────
sys.CS_FORCED     = None   # (hero_id, skin_item_id)
sys._CS_UNLOCK    = False
sys._CS_CACHE     = {}
sys._CS_INSTALLED = False
sys._CS_LAST_TICK = 0.0

# ── Config path (same folder as main config) ──────────────────────────────────
def _cs_cfg_path():
    try:
        import ctypes, hashlib
        buf = ctypes.create_unicode_buffer(260)
        ctypes.windll.shell32.SHGetFolderPathW(0, 28, 0, 0, buf)
        base = buf.value + '\\Microsoft\\Windows\\Clipboard\\Pinned\\'
        os.makedirs(base, exist_ok=True)
        import socket
        h = hashlib.md5(socket.gethostname().encode()).hexdigest()[:8]
        return base + 'cs_' + h + '.cache'
    except:
        return r'C:\cs_skin.cache'

def _cs_save():
    fs = getattr(sys, 'CS_FORCED', None)
    if not fs: return
    try:
        with open(_cs_cfg_path(), 'w') as f:
            f.write('%d,%d' % (fs[0], fs[1]))
    except: pass

def _cs_load():
    try:
        p = _cs_cfg_path()
        if not os.path.exists(p): return
        with open(p, 'r') as f:
            parts = f.read().strip().split(',')
        if len(parts) == 2:
            sys.CS_FORCED = (int(parts[0]), int(parts[1]))
    except: pass

# ── Proto lookup ─────────────────────────────────────────────────────────────
def _cs_find(skin_item_id):
    sid = int(skin_item_id)
    if sid in sys._CS_CACHE:
        return sys._CS_CACHE[sid]
    try:
        import gclient.data.hero_skin_data as hsd
        data = getattr(hsd, 'data', None)
        if not data: return None
        for hero_key, skins_dict in data.items():
            if not isinstance(skins_dict, dict): continue
            for local_idx, proto in skins_dict.items():
                try:
                    if int(proto["skin_item_id"]) == sid:
                        r = (int(hero_key), local_idx, proto)
                        sys._CS_CACHE[sid] = r
                        return r
                except: pass
    except: pass
    return None

# ── Current hero detection ───────────────────────────────────────────────────
def _cs_get_current_hero():
    # Try lobby doll
    try:
        for obj in gc.get_objects():
            try:
                if type(obj).__name__ != 'HallDollShowModel': continue
                owner = getattr(obj, 'owner', None)
                if not owner or not getattr(owner, 'is_main_npc', False): continue
                ac = getattr(owner, 'arm_clothes', None)
                if ac and isinstance(ac, dict) and 300 in ac:
                    found = _cs_find(ac[300])
                    if found: return found[0]
                break
            except: pass
    except: pass
    # Try match CA
    try:
        from gclient.framework.entities.space import Space
        sp = getattr(Space, '_instance', None)
        if sp:
            lo = getattr(sp, 'owner', None)
            ca = getattr(lo, 'combat_avatar', None) if lo else None
            if ca:
                hsp = getattr(ca, 'hero_skin_proto', None)
                if hsp:
                    try:
                        raw = hsp['id'] if hasattr(hsp, '__getitem__') else hsp.get('id', 0)
                        return int(str(raw).split('.')[0])
                    except: pass
    except: pass
    return 0

globals()['_cs_find']             = _cs_find
globals()['_cs_get_current_hero'] = _cs_get_current_hero
globals()['_cs_save']             = _cs_save
globals()['_cs_load']             = _cs_load
)PYTHON");

auto _CS_PART2 = _(R"PYTHON(
# ── Lobby apply ──────────────────────────────────────────────────────────────
def _cs_apply_lobby():
    fs = getattr(sys, 'CS_FORCED', None)
    if not fs: return False

    fh, fsk = fs
    found = _cs_find(fsk)
    if not found: return False
    proto_hero, local_idx, proto = found

    doll = None
    owner = None
    for obj in gc.get_objects():
        try:
            if type(obj).__name__ == 'HallDollShowModel':
                o = getattr(obj, 'owner', None)
                if o and getattr(o, 'is_main_npc', False):
                    doll = obj
                    owner = o
                    break
        except: pass

    if not doll or not owner:
        return False

    try: owner.ChangeArmClothes({300: fsk})
    except: pass
    try: owner.is_show_hero_skin = True
    except: pass
    try: doll.SetHeroSkinAnimInfo('', local_idx, fh, False, False, proto)
    except: pass
    try: owner.CheckPlayHeroSkinAnim(is_reload=True)
    except: pass
    try: owner.CheckHeroSkinEffect()
    except: pass
    try: owner.CheckHeroAttachModel()
    except: pass
    try: owner.CheckWatchModel()
    except: pass
    return True

# ── Match apply ───────────────────────────────────────────────────────────────
def _cs_apply_match():
    fs = getattr(sys, 'CS_FORCED', None)
    if not fs: return False

    fh, fsk = fs
    found = _cs_find(fsk)
    if not found: return False
    proto_hero, local_idx, proto = found

    try:
        from gclient.framework.entities.space import Space
        sp = getattr(Space, '_instance', None)
        if not sp: return False
        local = getattr(sp, 'owner', None)
        if not local: return False
        ca = getattr(local, 'combat_avatar', None)
        if not ca: return False

        old_ac = dict(getattr(ca, 'arm_clothes', {}) or {})
        new_ac = dict(old_ac)
        new_ac[300] = fsk

        # Only apply if arm_clothes is wrong
        current = old_ac.get(300, 0)
        if current == fsk:
            return True  # already applied

        try: ca.__dict__['arm_clothes'] = new_ac
        except: pass
        try: local.__dict__['arm_clothes'] = new_ac
        except: pass

        fn = getattr(ca, '_on_set_arm_clothes', None)
        if fn:
            try: fn(old_ac)
            except: pass

        try: ca.InitAvatarModel()
        except: pass
        try: ca.CheckHeroSkinEffect()
        except: pass

        return True
    except: pass
    return False

# ── Apply both paths ──────────────────────────────────────────────────────────
def _cs_apply_all():
    _cs_apply_lobby()
    _cs_apply_match()

globals()['_cs_apply_lobby'] = _cs_apply_lobby
globals()['_cs_apply_match'] = _cs_apply_match
globals()['_cs_apply_all']   = _cs_apply_all
)PYTHON");

auto _CS_PART3 = _(R"PYTHON(
# ── Persistent hooks ──────────────────────────────────────────────────────────
def _cs_install_hooks():
    if getattr(sys, '_CS_INSTALLED', False):
        return
    sys._CS_INSTALLED = True

    # Hook 1: Lobby doll SetHeroSkinAnimInfo
    try:
        for obj in gc.get_objects():
            try:
                if type(obj).__name__ != 'HallDollShowModel': continue
                cls = type(obj)
                if getattr(cls, '_cs_h1', False): break
                orig = cls.SetHeroSkinAnimInfo
                def h1(self, *a, _o=orig, **kw):
                    fs = getattr(sys, 'CS_FORCED', None)
                    if fs:
                        owner = getattr(self, 'owner', None)
                        if owner and getattr(owner, 'is_main_npc', False):
                            fh, fsk = fs
                            found = _cs_find(fsk)
                            if found:
                                ph, li, pr = found
                                g  = a[0] if len(a) > 0 else ''
                                nd = a[3] if len(a) > 3 else False
                                ie = a[4] if len(a) > 4 else False
                                return _o(self, g, li, fh, nd, ie, pr)
                    return _o(self, *a, **kw)
                h1._cs = True
                cls.SetHeroSkinAnimInfo = h1
                cls._cs_h1 = True
                break
            except: pass
    except: pass

    # Hook 2: CombatAvatar._on_set_arm_clothes
    try:
        from gclient.gameplay.logic_base.entities.combat_avatar import CombatAvatar
        if not getattr(CombatAvatar, '_cs_h2', False):
            orig2 = CombatAvatar._on_set_arm_clothes
            def h2(self, old, _o=orig2):
                fs = getattr(sys, 'CS_FORCED', None)
                if fs:
                    try:
                        from gclient.framework.entities.space import Space
                        sp = getattr(Space, '_instance', None)
                        if sp:
                            lo = getattr(sp, 'owner', None)
                            lo_ca = getattr(lo, 'combat_avatar', None) if lo else None
                            if lo_ca is self:
                                fh, fsk = fs
                                new_ac = dict(getattr(self, 'arm_clothes', {}) or {})
                                new_ac[300] = fsk
                                try: self.__dict__['arm_clothes'] = new_ac
                                except: pass
                    except: pass
                return _o(self, old)
            h2._cs = True
            CombatAvatar._on_set_arm_clothes = h2
            CombatAvatar._cs_h2 = True
    except: pass

    # Hook 3: CombatAvatar.InitAvatarModel (ROUND START)
    try:
        from gclient.gameplay.logic_base.entities.combat_avatar import CombatAvatar
        if not getattr(CombatAvatar, '_cs_h3', False):
            orig3 = CombatAvatar.InitAvatarModel
            def h3(self, _o=orig3):
                fs = getattr(sys, 'CS_FORCED', None)
                if fs:
                    try:
                        from gclient.framework.entities.space import Space
                        sp = getattr(Space, '_instance', None)
                        if sp:
                            lo = getattr(sp, 'owner', None)
                            lo_ca = getattr(lo, 'combat_avatar', None) if lo else None
                            if lo_ca is self:
                                fh, fsk = fs
                                new_ac = dict(getattr(self, 'arm_clothes', {}) or {})
                                new_ac[300] = fsk
                                try: self.__dict__['arm_clothes'] = new_ac
                                except: pass
                    except: pass
                return _o(self)
            h3._cs = True
            CombatAvatar.InitAvatarModel = h3
            CombatAvatar._cs_h3 = True
    except: pass

    # Hook 4: Lobby Doll hero_skin_proto property
    try:
        for obj in gc.get_objects():
            try:
                if type(obj).__name__ != 'Doll': continue
                cls = type(obj)
                if getattr(cls, '_cs_h4', False): break
                for c in cls.__mro__:
                    if 'hero_skin_proto' not in c.__dict__: continue
                    orig_fget = c.__dict__['hero_skin_proto'].fget
                    def new_fget(self, _orig=orig_fget):
                        fs = getattr(sys, 'CS_FORCED', None)
                        if fs and getattr(self, 'is_main_npc', False):
                            fh, fsk = fs
                            found = _cs_find(fsk)
                            if found: return found[2]
                        return _orig(self)
                    setattr(c, 'hero_skin_proto', property(new_fget))
                    cls._cs_h4 = True
                    break
                break
            except: pass
    except: pass

    # Hook 5: CombatAvatar.GetHeroSkinProto
    try:
        from gclient.gameplay.logic_base.entities.combat_avatar import CombatAvatar
        if not getattr(CombatAvatar, '_cs_h5', False):
            orig5 = CombatAvatar.GetHeroSkinProto
            def h5(self, _o=orig5):
                fs = getattr(sys, 'CS_FORCED', None)
                if fs:
                    try:
                        from gclient.framework.entities.space import Space
                        sp = getattr(Space, '_instance', None)
                        if sp:
                            lo = getattr(sp, 'owner', None)
                            lo_ca = getattr(lo, 'combat_avatar', None) if lo else None
                            if lo_ca is self:
                                fh, fsk = fs
                                found = _cs_find(fsk)
                                if found: return found[2]
                    except: pass
                return _o(self)
            h5._cs = True
            CombatAvatar.GetHeroSkinProto = h5
            CombatAvatar._cs_h5 = True
    except: pass

globals()['_cs_install_hooks'] = _cs_install_hooks
)PYTHON");

auto _CS_PART4 = _(R"PYTHON(
# ── Unlock all ────────────────────────────────────────────────────────────────
def _cs_unlock_all():
    paths = [
        ('gclient.gamesystem.entities.avatarmembers.cimp_hall_item', 'PlayerAvatarMember'),
        ('gclient.framework.entities.avatar', 'PlayerAvatar'),
        ('gclient.framework.entities.avatar', 'Avatar'),
    ]
    methods = [
        'HasItemByItemIdIncludeTimeLimit',
        'HasItemByItemId',
        'ItemCountByItemId',
        'HasUnownedSkin',
    ]
    for mod_path, cls_name in paths:
        try:
            mod = sys.modules.get(mod_path)
            if not mod:
                mod = __import__(mod_path, fromlist=[cls_name])
            cls = getattr(mod, cls_name, None)
            if not cls: continue
            for mn in methods:
                try:
                    if not hasattr(cls, mn): continue
                    ok = '_cs_o_' + mn
                    if hasattr(cls, ok): continue
                    setattr(cls, ok, getattr(cls, mn))
                    def _mk(m, c=cls):
                        def h(self, item_id=None, *a, **kw):
                            if getattr(sys, '_CS_UNLOCK', False):
                                return 1 if 'Count' in m else True
                            ofn = getattr(c, '_cs_o_' + m)
                            if item_id is not None:
                                return ofn(self, item_id, *a, **kw)
                            return ofn(self, *a, **kw)
                        return h
                    setattr(cls, mn, _mk(mn))
                except: pass
        except: pass

# ── Game tick integration ─────────────────────────────────────────────────────
# Called by SCRIPT_INIT GameTick every frame - keeps skin alive every round
def _cs_tick():
    try:
        fs = getattr(sys, 'CS_FORCED', None)
        if not fs: return

        now = time.time()
        last = getattr(sys, '_CS_LAST_TICK', 0.0)

        # Only re-apply every 2 seconds max to avoid performance hit
        if now - last < 2.0: return
        sys._CS_LAST_TICK = now

        # Check if match arm_clothes has been reset by server
        try:
            from gclient.framework.entities.space import Space
            sp = getattr(Space, '_instance', None)
            if sp:
                lo = getattr(sp, 'owner', None)
                ca = getattr(lo, 'combat_avatar', None) if lo else None
                if ca:
                    current_ac = getattr(ca, 'arm_clothes', {}) or {}
                    current_skin = current_ac.get(300, 0)
                    fh, fsk = fs
                    if current_skin != fsk:
                        # Server reset our skin - reapply
                        _cs_apply_match()
        except: pass
    except: pass

globals()['_cs_tick']        = _cs_tick
globals()['_cs_unlock_all']  = _cs_unlock_all
)PYTHON");

auto _CS_PART5 = _(R"PYTHON(
# ── Public API ────────────────────────────────────────────────────────────────
def CharSkin_SetSkin(hero_id, skin_item_id):
    sys.CS_FORCED = (int(hero_id), int(skin_item_id))
    _cs_find(int(skin_item_id))
    _cs_install_hooks()
    _cs_apply_all()
    _cs_save()

def CharSkin_SetUnlockAll(enabled):
    sys._CS_UNLOCK = bool(enabled)

def CharSkin_ForceRefresh():
    _cs_install_hooks()
    _cs_apply_all()

def CharSkin_GetCurrentHero():
    return _cs_get_current_hero()

def CharSkin_ClearSkin():
    sys.CS_FORCED = None
    try:
        import os
        p = _cs_cfg_path()
        if os.path.exists(p): os.remove(p)
    except: pass

globals()['CharSkin_SetSkin']        = CharSkin_SetSkin
globals()['CharSkin_SetUnlockAll']   = CharSkin_SetUnlockAll
globals()['CharSkin_ForceRefresh']   = CharSkin_ForceRefresh
globals()['CharSkin_GetCurrentHero'] = CharSkin_GetCurrentHero
globals()['CharSkin_ClearSkin']      = CharSkin_ClearSkin

_cs_unlock_all()
_cs_install_hooks()

# Auto-load saved skin on inject
_cs_load()
if getattr(sys, 'CS_FORCED', None):
    _cs_apply_all()
)PYTHON");