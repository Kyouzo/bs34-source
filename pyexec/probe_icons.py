# Live icon probe.
#
# Answers one question: given a catalog item (hero / gun / knife), what is the
# game's own path from the item record to icon bytes we can drop in ipc/.
#
# Injected by cmd.py with BASE and mod in globals. Writes probe_icons_out.txt
# next to this file and mirrors progress to ipc/runtime_err.txt so the result
# is readable even if the flush at the end never runs.
#
# Sample ids come from reference/skin-catalog/skin_rows.json:
#   hero  (item, hero_id, hero_skin_id, icon)
#   gun   (item, sub_type, guise template_id, icon)
#   knife (item, sub_type, guise template_id, icon)

import base64
import os
import sys
import time
import traceback

try:
    import json
except Exception:
    json = None

BASE = globals().get("BASE") or os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(BASE, "probe_icons_out.txt")

HERO_SAMPLES = [
    (3000010070, 115, 1, 13341),
    (3000010101, 101, 2, 14020),
    (3000010103, 101, 4, 16109),
    (3000010000, 101, 0, 11705),
]
GUN_SAMPLES = [
    (510010010, 510, 11199001, 5100100100),
    (520010010, 520, 0, 0),
    (530010010, 530, 0, 0),
]
KNIFE_SAMPLES = [
    (2000000010, 210, 91000001, 20100004300),
    (2000000020, 210, 91000002, 20000000200),
]

ICON_NAMES = [
    "img_og_role_skin_1",
    "img_og_role_skin_2",
    "img_ig_role_icon_big_3000010101",
    "icon_item_weapon_m4a1_skin_15",
    "icon_item_weapon_m4a1_skin_15.png",
    "icon_item_weapon_glock_skin_04",
]

_lines = []
_dirty = 0


def log(msg):
    global _dirty
    try:
        _lines.append(str(msg))
    except Exception:
        return
    _dirty += 1
    if _dirty >= 40:
        flush()


def flush():
    global _dirty
    _dirty = 0
    try:
        tmp = OUT + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            f.write("\n".join(_lines))
        os.replace(tmp, OUT)
    except Exception:
        pass


def status(msg):
    try:
        rt = globals().get("mod")
        if rt is not None and hasattr(rt, "_sys_log"):
            rt._sys_log("[probe:icons] " + str(msg)[:600])
    except Exception:
        pass


def t(v, n=400):
    try:
        s = repr(v)
    except Exception as ex:
        s = "<repr err %r>" % (ex,)
    if len(s) > n:
        s = s[:n] + "..."
    return s


def call(label, fn, *args, **kwargs):
    if fn is None:
        log("%s -> <unavailable>" % (label,))
        return None
    try:
        r = fn(*args, **kwargs)
    except Exception as ex:
        log("%s !! %r" % (label, ex))
        return None
    log("%s -> %s" % (label, t(r, 500)))
    return r


def as_int(v, default=0):
    try:
        return int(v)
    except Exception:
        return default


def dget(obj, key, default=None):
    try:
        if hasattr(obj, "get"):
            return obj.get(key, default)
    except Exception:
        pass
    return default


# ---------------------------------------------------------------------------
# 0. context
# ---------------------------------------------------------------------------
log("=== probe_icons %s ===" % (time.strftime("%Y-%m-%d %H:%M:%S"),))
log("python=%s" % (sys.version.replace("\n", " "),))
log("cwd=%r" % (os.getcwd(),))
log("BASE=%r" % (BASE,))
try:
    log("sys.executable=%r" % (sys.executable,))
except Exception:
    pass

try:
    import builtins as _b

    log("builtins keys: %s" % (
        [k for k in dir(_b) if not k.startswith("_") and
         any(w in k.lower() for w in ("env", "gui", "client", "game", "gshare", "genv"))],
    ))
except Exception:
    traceback.print_exc()

status("context done")

# ---------------------------------------------------------------------------
# 1. ui_icon_data: the name/id -> ??? table
# ---------------------------------------------------------------------------
log("")
log("=== 1. gclient.data.ui_icon_data ===")
uid = None
try:
    import gclient.data.ui_icon_data as uid

    d = getattr(uid, "data", None)
    log("module dir=%s" % ([x for x in dir(uid) if not x.startswith("__")],))
    log("data type=%s len=%s" % (type(d).__name__, getattr(d, "__len__", lambda: -1)()))
    try:
        keys = list(d.keys())
        log("first keys=%s" % (t(keys[:40], 800),))
    except Exception:
        log("keys err %r" % (traceback.format_exc(),))
    try:
        items = list(d.items())
        for k, v in items[:12]:
            log("  [%s] = %s" % (t(k, 80), t(v, 320)))
        if len(items) > 12:
            for k, v in items[-6:]:
                log("  (tail) [%s] = %s" % (t(k, 80), t(v, 320)))
    except Exception:
        log("items err %r" % (traceback.format_exc(),))

    probe_keys = []
    for hero in HERO_SAMPLES:
        probe_keys += [hero[3], str(hero[3]), hero[0], str(hero[0])]
    for gun in GUN_SAMPLES:
        probe_keys += [gun[3], str(gun[3]), gun[0], str(gun[0]), gun[2], str(gun[2])]
    for kn in KNIFE_SAMPLES:
        probe_keys += [kn[3], str(kn[3]), kn[0], str(kn[0]), kn[2], str(kn[2])]
    probe_keys += ICON_NAMES

    for k in probe_keys:
        if k in (0, "0"):
            continue
        try:
            hit = d.get(k)
        except Exception as ex:
            log("  get(%s) !! %r" % (t(k, 60), ex))
            continue
        if hit is not None:
            log("  HIT %s -> %s" % (t(k, 60), t(hit, 500)))
    # any key mentioning img_og_role_skin
    try:
        ks = list(d.keys())
        hits = [k for k in ks if isinstance(k, str) and "role_skin" in k]
        log("  role_skin keys=%d sample=%s" % (len(hits), t(hits[:20], 600)))
        hits2 = [k for k in ks if isinstance(k, str) and "weapon" in k and "skin" in k]
        log("  weapon_skin keys=%d sample=%s" % (len(hits2), t(hits2[:20], 600)))
    except Exception:
        log("  key scan err %r" % (traceback.format_exc(),))
except Exception:
    log("ui_icon_data ERR %r" % (traceback.format_exc(),))

status("ui_icon_data done")
flush()

# ---------------------------------------------------------------------------
# 2. client_env: url / cloud-res / texture accessors
# ---------------------------------------------------------------------------
log("")
log("=== 2. client_env ===")
genv = None
try:
    import builtins as _b2

    for name in ("genv", "game_env", "client_env", "env", "gclient_env"):
        obj = getattr(_b2, name, None)
        if obj is not None:
            log("builtins.%s = %s" % (name, t(obj, 200)))
            if genv is None:
                genv = obj
except Exception:
    log("builtins scan err %r" % (traceback.format_exc(),))

if genv is None:
    try:
        import gclient.client_env as ce

        for name in dir(ce):
            obj = getattr(ce, name, None)
            if obj is not None and type(obj).__name__.lower().endswith("env"):
                log("gclient.client_env.%s = %s" % (name, t(obj, 200)))
                genv = obj
                break
    except Exception:
        log("client_env module scan err %r" % (traceback.format_exc(),))

if genv is None:
    log("no ClientEnv instance found")
else:
    try:
        names = [n for n in dir(genv) if not n.startswith("__")]
        keep = [n for n in names if any(
            w in n.lower() for w in
            ("url", "cloud", "host", "address", "dns", "texture", "icon", "res"))
        ]
        log("env type=%s" % (type(genv).__name__,))
        log("env matching members (%d)=%s" % (len(keep), t(keep, 2000)))
    except Exception:
        log("env dir err %r" % (traceback.format_exc(),))

    for attr in ("cloud_res_address", "cloud_res_url", "cloudres_address",
                 "cloud_res_host", "dns_host", "res_address", "cdn_host",
                 "cloud_res_dir", "game_name", "app_id"):
        try:
            v = getattr(genv, attr, "<missing>")
        except Exception as ex:
            v = "<err %r>" % (ex,)
        log("  attr %s = %s" % (attr, t(v, 300)))

    # texture accessors on every icon id we have
    ids = []
    for hero in HERO_SAMPLES:
        ids.append(("hero", hero[0], hero[3]))
    for gun in GUN_SAMPLES:
        ids.append(("gun", gun[0], gun[3]))
    for kn in KNIFE_SAMPLES:
        ids.append(("knife", kn[0], kn[3]))

    for kind, item, icon in ids:
        if not icon:
            continue
        log("  --- %s item=%s icon=%s" % (kind, item, icon))
        call("    GetTextureUrl", getattr(genv, "GetTextureUrl", None), icon)
        call("    GetTextureUrlAndType", getattr(genv, "GetTextureUrlAndType", None), icon)
        call("    GetRawTextureKeyById", getattr(genv, "GetRawTextureKeyById", None), icon)
        raw = call("    GetTextureById", getattr(genv, "GetTextureById", None), icon)
        if raw is not None:
            try:
                log("      texture dir=%s" % ([x for x in dir(raw) if not x.startswith("__")][:40],))
            except Exception:
                pass
            for a in ("width", "height", "file", "path", "url", "name", "data", "key"):
                try:
                    v = getattr(raw, a, "<missing>")
                except Exception as ex:
                    v = "<err %r>" % (ex,)
                if v != "<missing>":
                    log("      tex.%s = %s" % (a, t(v, 160)))
        raw2 = call("    GetRawTextureById", getattr(genv, "GetRawTextureById", None), icon)
        if raw2 is not None and raw2 is not raw:
            try:
                log("      raw dir=%s" % ([x for x in dir(raw2) if not x.startswith("__")][:40],))
            except Exception:
                pass

    # name-based attempts
    for name in ICON_NAMES[:4]:
        log("  --- name=%r" % (name,))
        call("    GetTextureUrl(name)", getattr(genv, "GetTextureUrl", None), name)
        call("    GetTextureUrlAndType(name)", getattr(genv, "GetTextureUrlAndType", None), name)
        call("    GetTextureById(name)", getattr(genv, "GetTextureById", None), name)

    call("GetTextureAutoDownloadUrls", getattr(genv, "GetTextureAutoDownloadUrls", None))

    # cloud res helpers
    call("PrepareExtraFileRequestAddress()", getattr(genv, "PrepareExtraFileRequestAddress", None))
    try:
        fn = getattr(genv, "_PrepareExtraFileRequestAddress", None)
        if fn is not None:
            log("_PrepareExtraFileRequestAddress signature=%s" %
                (t(getattr(fn, "__code__", None), 200),))
    except Exception:
        pass

status("client_env done")
flush()

# ---------------------------------------------------------------------------
# 3. module-level secrets: anything that looks like a cloud-res base
# ---------------------------------------------------------------------------
log("")
log("=== 3. module globals scan ===")
try:
    seen = 0
    for name in sorted(sys.modules):
        if not (name.startswith("gclient") or name.startswith("gshare")):
            continue
        m = sys.modules.get(name)
        if m is None:
            continue
        try:
            vs = vars(m)
        except Exception:
            continue
        for k, v in vs.items():
            if k.startswith("__") or not isinstance(v, str):
                continue
            lv = v.lower()
            if "easebar" in lv or ("http" in lv and "cloud" in lv) or ("cloudres" in lv and len(lv) < 200):
                log("  %s.%s = %s" % (name, k, t(v, 220)))
                seen += 1
                if seen > 60:
                    break
        if seen > 60:
            break
    if not seen:
        log("  none")
except Exception:
    log("globals scan err %r" % (traceback.format_exc(),))

status("globals done")
flush()

# ---------------------------------------------------------------------------
# 4. game resolvers for icon names
# ---------------------------------------------------------------------------
log("")
log("=== 4. resolvers ===")
try:
    from gclient.util import gun_skin_util as gsu

    for item, sub, tpl, icon in GUN_SAMPLES + KNIFE_SAMPLES:
        log("  --- item=%s sub=%s tpl=%s" % (item, sub, tpl))
        call("    GetGunIconBySkinGuiseItemId(item)", getattr(gsu, "GetGunIconBySkinGuiseItemId", None), item)
        call("    GetGunIconBySkinGuiseItemId(tpl)", getattr(gsu, "GetGunIconBySkinGuiseItemId", None), tpl)
        call("    GetGunIdByGuiseItemId(item)", getattr(gsu, "GetGunIdByGuiseItemId", None), item)
        call("    GetGunIdBySkinItemId(item)", getattr(gsu, "GetGunIdBySkinItemId", None), item)
        call("    GetEquipIdBySkinOrGuiseItemId(item)", getattr(gsu, "GetEquipIdBySkinOrGuiseItemId", None), item)
        call("    GetRealGunSkinIcon",
             getattr(gsu, "GetRealGunSkinIcon", None), item, 0, tpl, tpl)
except Exception:
    log("gun_skin_util ERR %r" % (traceback.format_exc(),))

try:
    from gclient.util import hero_data_util as hdu

    for item, hid, sid, icon in HERO_SAMPLES:
        log("  --- hero item=%s hid=%s sid=%s icon=%s" % (item, hid, sid, icon))
        call("    GetV3IconByHeroAndSkinItem(hid,item)",
             getattr(hdu, "GetV3IconByHeroAndSkinItem", None), hid, item)
        call("    GetV3IconByHeroAndSkinItem(hid,sid)",
             getattr(hdu, "GetV3IconByHeroAndSkinItem", None), hid, sid)
        for an in ("GetRoleSkinIcon", "GetHeroSkinIcon", "GetHeroIcon", "GetSkinIcon"):
            call("    " + an, getattr(hdu, an, None), hid, sid)
except Exception:
    log("hero_data_util ERR %r" % (traceback.format_exc(),))

status("resolvers done")
flush()

# ---------------------------------------------------------------------------
# 5. ui_bake_texture: realtime bake + network texture
# ---------------------------------------------------------------------------
log("")
log("=== 5. ui_bake_texture ===")
try:
    from gclient.framework.ui.widgets import ui_bake_texture as ubt

    cls = getattr(ubt, "UIBakeTexture", None)
    log("class=%s" % (t(cls, 120),))
    names = [n for n in dir(ubt) if not n.startswith("__")]
    log("module globals (%d)=%s" % (len(names), t(names[:80], 2000)))
    for n in names:
        v = getattr(ubt, n, None)
        if isinstance(v, str) and v:
            log("  %s = %s" % (n, t(v, 200)))
        elif isinstance(v, (dict, list, tuple, set)) and v:
            log("  %s = %s" % (n, t(v, 300)))

    if cls is not None:
        for item, sub, tpl, icon in GUN_SAMPLES[:2] + KNIFE_SAMPLES[:1]:
            if not tpl:
                continue
            log("  --- bake tpl=%s" % (tpl,))
            call("    GetTextureType(tpl)", getattr(cls, "GetTextureType", None), tpl)
            call("    CheckGunRealtimeIconIconExist(equip=tpl, skin=tpl)",
                 getattr(cls, "CheckGunRealtimeIconIconExist", None), tpl, tpl)
            call("    CheckGunRealtimeIconIconExist(skin=tpl)",
                 getattr(cls, "CheckGunRealtimeIconIconExist", None), 0, tpl)
except Exception:
    log("ui_bake_texture ERR %r" % (traceback.format_exc(),))

status("ui_bake_texture done")
flush()

# ---------------------------------------------------------------------------
# 6. filesystem: what exists right now
# ---------------------------------------------------------------------------
log("")
log("=== 6. filesystem ===")


def ls(label, path, pattern=None, limit=60):
    try:
        if not os.path.isdir(path):
            log("  %s MISSING %r" % (label, path))
            return []
        names = os.listdir(path)
        if pattern is not None:
            names = [n for n in names if pattern in n.lower()]
        names = sorted(names)
        log("  %s %r count=%d" % (label, path, len(names)))
        for n in names[:limit]:
            try:
                st = os.stat(os.path.join(path, n))
                log("    %s %d %s" % (n, st.st_size, time.strftime("%H:%M:%S", time.localtime(st.st_mtime))))
            except Exception:
                log("    %s" % (n,))
        return names
    except Exception as ex:
        log("  %s err %r" % (label, ex))
        return []


cands = []
try:
    cands.append(os.getcwd())
    cands.append(os.path.dirname(os.getcwd()))
    exe = sys.executable
    if exe:
        cands.append(os.path.dirname(exe))
        cands.append(os.path.dirname(os.path.dirname(exe)))
except Exception:
    pass
cands.append(r"D:\SteamLibrary\steamapps\common\BLOODSTRIKE")

game_root = None
for c in cands:
    if c and os.path.isdir(os.path.join(c, "LocalData")):
        game_root = c
        break
log("game_root=%r" % (game_root,))

if game_root:
    ls("RealTimeIcons", os.path.join(game_root, "LocalData", "RealTimeIcons"))
    ls("CloudResCache", os.path.join(game_root, "LocalData", "CloudResCache"), limit=10)
    ls("Patch", os.path.join(game_root, "LocalData", "Patch"), limit=22)

status("filesystem done")
flush()

# ---------------------------------------------------------------------------
# 7. the decisive test: url -> bytes
# ---------------------------------------------------------------------------
log("")
log("=== 7. url fetch test ===")
urls = []
try:
    if genv is not None and hasattr(genv, "GetTextureUrl"):
        for item, hid, sid, icon in HERO_SAMPLES[:2]:
            u = call("url(hero icon %s)" % (icon,), genv.GetTextureUrl, icon)
            if isinstance(u, str) and u:
                urls.append(u)
        for item, sub, tpl, icon in GUN_SAMPLES[:1] + KNIFE_SAMPLES[:1]:
            u = call("url(%s icon %s)" % (sub, icon), genv.GetTextureUrl, icon)
            if isinstance(u, str) and u:
                urls.append(u)
    if genv is not None and hasattr(genv, "GetCloudResDirByUrl"):
        for u in urls[:3]:
            call("GetCloudResDirByUrl", genv.GetCloudResDirByUrl, u)
except Exception:
    log("url collect err %r" % (traceback.format_exc(),))

for u in urls[:4]:
    log("  --- fetch %s" % (t(u, 220),))
    try:
        import ssl
        import urllib.request

        ctx = ssl.create_default_context()
        ctx.check_hostname = False
        ctx.verify_mode = ssl.CERT_NONE
        req = urllib.request.Request(u, headers={
            "User-Agent": "UnityPlayer/2021.3.45f1 (UnityWebRequest/1.0, libcurl/8.5.0-DEV)",
            "Accept": "*/*",
        })
        t0 = time.time()
        with urllib.request.urlopen(req, timeout=8, context=ctx) as resp:
            body = resp.read(200000)
            log("    status=%s len=%d secs=%.2f" % (resp.status, len(body), time.time() - t0))
        head = body[:16]
        log("    magic=%r" % (head,))
        if body[:4] == b"\x89PNG":
            log("    PNG")
        elif body[:4] == b"RIFF" and body[8:12] == b"WEBP":
            log("    WEBP")
        elif body[:3] == b"\xff\xd8\xff":
            log("    JPEG")
        dst = os.path.join(BASE, "probe_icons_dl.bin")
        with open(dst, "wb") as f:
            f.write(body)
        log("    saved %r (%d bytes)" % (dst, len(body)))
    except Exception as ex:
        log("    fetch err %r" % (ex,))

status("fetch done")

# ---------------------------------------------------------------------------
# 8. summary
# ---------------------------------------------------------------------------
log("")
log("=== done ===")
flush()
status("probe_icons finished, %d lines" % (len(_lines),))
print("PROBE_ICONS OK lines=%d" % (len(_lines),))
