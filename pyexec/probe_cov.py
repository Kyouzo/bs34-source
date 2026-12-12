# Catalog icon coverage probe (v3).
#
# Question: for every row the catalog actually ships, is there a resolvable
# icon name and an md5 the CDN serves? Answers with numbers, not guesses.
#
# Reuses the runtime's own classifier so the counts match what the menu shows.

import os
import sys
import time
import traceback

try:
    import json
except Exception:
    json = None

BASE = globals().get("BASE") or os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(BASE, "probe_cov_out.txt")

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


def t(v, n=300):
    try:
        s = repr(v)
    except Exception as ex:
        s = "<repr err %r>" % (ex,)
    return s[:n]


log("=== probe_cov %s ===" % (time.strftime("%Y-%m-%d %H:%M:%S"),))

# ---------------------------------------------------------------------------
# 1. live icon table
# ---------------------------------------------------------------------------
import gclient.data.ui_icon_data as uid

icon_data = uid.data
log("ui_icon_data entries=%d" % (len(icon_data),))

FALLBACK_NAME = None
try:
    sample = next(iter(icon_data.data.values()))
    log("entry sample keys=%s" % (sorted(sample.keys())[:24],))
except Exception:
    log("entry sample err %r" % (traceback.format_exc(),))


def icon_names(icon_id):
    """Both paths the table can give us, ui first, default second."""
    out = []
    try:
        rec = icon_data.get(int(icon_id))
    except Exception:
        rec = None
    if not isinstance(rec, dict):
        return out
    for k in ("ui_icon_path", "default_icon_path"):
        v = rec.get(k)
        if isinstance(v, str) and v and v.rsplit('/', 1)[-1].lower() != 'test.png':
            if v not in out:
                out.append(v)
    return out


# ---------------------------------------------------------------------------
# 2. classify exactly like the runtime does
# ---------------------------------------------------------------------------
import gclient.data.lobby_item_data as lobby
import gclient.data.gun_skin_template_data as gun

VERSION_HERO, VERSION_GUN = 1, 1
MELEE_SUB = (201, 202, 203, 206, 207, 210)
GUN_SUB = (510, 520, 530, 540, 550, 560)


def transient(proto):
    try:
        if not proto:
            return True
        if proto.get("is_transient") or proto.get("transient"):
            return True
    except Exception:
        pass
    return False


heroes = []   # (item, icon_id, name)
guns = []     # (item, type, icon_id, name)
for proto in lobby.data.values():
    try:
        if transient(proto):
            continue
        iid = int(proto["id"])
        subtype = int(proto.get("sub_type") or 0)
        name = str(proto.get("name") or "")
        if not name or any(w in name.lower() for w in ("placeholder", "\u5360\u4f4d", "\u5360\u5751")):
            continue
        icon = int(proto.get("icon") or 0)
        if subtype == 300 and "hero_skin_id" in proto:
            heroes.append((iid, icon, name))
            continue
        if int(proto.get("quality") or 0) < 4:
            continue
        typ = 2 if subtype in GUN_SUB else 3 if subtype in MELEE_SUB else 0
        if not typ:
            continue
        tid = int((proto.get("guise") or {}).get("template_id") or 0)
        template = gun.data.get(tid)
        if template is None and subtype != 210:
            continue
        if not (0 < tid <= 0xFFFFFFFF):
            continue
        guns.append((tid, typ, icon, name))
    except (KeyError, TypeError, ValueError):
        continue

log("")
log("classified heroes=%d guns=%d" % (len(heroes), len(guns)))

# distinct icon ids
hero_icons = {}
for item, icon, name in heroes:
    hero_icons.setdefault(icon, []).append(item)
gun_icons = {}
for item, typ, icon, name in guns:
    gun_icons.setdefault(icon, []).append(item)

log("distinct hero icon ids=%d (zero=%d)" %
    (len(hero_icons), len(hero_icons.get(0, []))))
log("distinct gun  icon ids=%d (zero=%d)" %
    (len(gun_icons), len(gun_icons.get(0, []))))

# ---------------------------------------------------------------------------
# 3. resolve names + md5
# ---------------------------------------------------------------------------
md5map = {}
try:
    import builtins as _b

    g = getattr(_b, "genv", None)
    raw = getattr(g, "gdl_spike_cloud_res", None)
    if isinstance(raw, dict):
        md5map = raw
        log("md5 map from genv.gdl_spike_cloud_res len=%d" % (len(md5map),))
except Exception:
    log("genv md5 err %r" % (traceback.format_exc(),))

if not md5map:
    p = r"D:\SteamLibrary\steamapps\common\BLOODSTRIKE\LocalData\Patch\spike_cloud_res.txt"
    try:
        with open(p, "r", encoding="utf-8", errors="ignore") as f:
            md5map = json.load(f)
        log("md5 map from file len=%d" % (len(md5map),))
    except Exception as ex:
        log("md5 file err %r" % (ex,))

lower_map = {}
for k, v in md5map.items():
    try:
        lower_map[k.lower()] = v
    except Exception:
        pass


def md5_for(names):
    for n in names:
        v = md5map.get(n)
        if isinstance(v, str) and v:
            return v, n
        v = lower_map.get(n.lower())
        if isinstance(v, str) and v:
            return v, n
    return None, None


def report(label, bucket):
    hit = 0
    miss = []
    no_name = []
    per_sample = []
    for icon, items in bucket.items():
        if not icon:
            no_name.append(("icon0", items[:1]))
            continue
        names = icon_names(icon)
        if not names:
            no_name.append((icon, items[:1]))
            continue
        md5, used = md5_for(names)
        if md5:
            hit += 1
            if len(per_sample) < 6:
                per_sample.append((icon, used, md5, items[0]))
        else:
            if len(miss) < 12:
                miss.append((icon, names, items[0]))
    log("")
    log("--- %s ---" % (label,))
    log("  icon groups=%d hit=%d miss=%d no_name=%d" %
        (len(bucket), hit, len(miss), len(no_name)))
    for s in per_sample:
        log("  sample icon=%s name=%s md5=%s item=%s" % s)
    for icon, names, item in miss[:8]:
        log("  MISS icon=%s names=%s item=%s" % (icon, t(names, 160), item))
    for icon, items in no_name[:5]:
        log("  NONAME icon=%s item=%s" % (icon, items[0] if items else None))


report("heroes", hero_icons)
report("guns", gun_icons)

# item-level coverage (what the UI actually needs)
def item_report(label, rows):
    ok = 0
    bad = []
    for row in rows:
        item, icon, name = row[0], row[1], row[-1]
        names = icon_names(icon) if icon else []
        md5, used = md5_for(names) if names else (None, None)
        if md5:
            ok += 1
        else:
            if len(bad) < 10:
                bad.append((item, icon, t(names, 120), name))
    log("")
    log("--- %s items: %d/%d resolvable ---" % (label, ok, len(rows)))
    for b in bad[:8]:
        log("  BAD item=%s icon=%s names=%s name=%r" % b)
    flush()


item_report("hero", heroes)
item_report("gun", guns)
