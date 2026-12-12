# Icon download-lane probe (v2).
#
# Question: can the game itself turn an icon NAME into bytes on disk, and what
# is the URL template it uses? Probe v1 proved the name resolver
# (ui_icon_data.data[id].ui_icon_path). This one drives the download side.
#
# Injected by cmd.py with BASE and mod in globals. Writes probe_dl_out.txt.

import os
import sys
import time
import traceback

try:
    import json
except Exception:
    json = None

BASE = globals().get("BASE") or os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(BASE, "probe_dl_out.txt")

# names proven to exist in Patch/spike_cloud_res.txt (name -> md5)
TEST_NAMES = [
    "icon_item_weapon_m4a1_skin_15.png",
    "img_og_role_skin_28.png",
    "img_ig_role_icon_big_3001010431.png",
]

# members worth dumping verbatim: the whole cloud-res / download config
URL_MEMBERS = [
    "file_http_url", "md5_http_url",
    "gdl_cloudres_request_address", "gdl_cloudres_config_name",
    "gdl_host", "gdl_spike_cloud_res",
    "patch_list_url", "patch_md5_url",
    "cloud_res_dir",
    "enable_download_icon", "download_icon_urls", "pre_load_icon_urls",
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
    flush()
    try:
        p = os.path.join(BASE, "..", "ipc", "runtime_err.txt")
        with open(p, "a", encoding="utf-8") as f:
            f.write("[probe_dl] %s\n" % (msg,))
    except Exception:
        pass


def t(v, n=400):
    try:
        if isinstance(v, (dict, list, tuple, set)):
            s = repr(v)
        else:
            s = str(v)
    except Exception as ex:
        s = "<str err %r>" % (ex,)
    return s[:n]


def brief(v, n=6):
    """Type + length + head of a container, without exploding on big values."""
    try:
        ty = type(v).__name__
        try:
            ln = len(v)
        except Exception:
            ln = None
        head = None
        try:
            if isinstance(v, dict):
                items = list(v.items())[:n]
                head = [(t(k, 80), t(val, 120)) for k, val in items]
            elif isinstance(v, (list, tuple, set)):
                head = [t(x, 120) for x in list(v)[:n]]
        except Exception as ex:
            head = "<head err %r>" % (ex,)
        return "type=%s len=%s head=%s" % (ty, ln, t(head, 700))
    except Exception as ex:
        return "<brief err %r>" % (ex,)


def call(label, fn, *args, **kwargs):
    if fn is None:
        log("%s: <missing>" % (label,))
        return None
    try:
        t0 = time.time()
        r = fn(*args, **kwargs)
        log("%s -> %s  (%.2fs)" % (label, t(r, 300), time.time() - t0))
        return r
    except Exception as ex:
        log("%s ERR %r" % (label, ex))
        return None


def snapshot_cache(root):
    try:
        return set(os.listdir(root))
    except Exception as ex:
        log("  snapshot err %r" % (ex,))
        return set()


log("=== probe_dl %s ===" % (time.strftime("%Y-%m-%d %H:%M:%S"),))
log("BASE=%r" % (BASE,))

# ---------------------------------------------------------------------------
# 0. find the env
# ---------------------------------------------------------------------------
genv = None
try:
    import builtins as _b

    for name in ("genv", "game_env", "client_env", "gclient_env"):
        obj = getattr(_b, name, None)
        if obj is not None:
            log("builtins.%s = %s" % (name, t(obj, 160)))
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
                genv = obj
                log("module-fallback %s=%s" % (name, t(obj, 160)))
                break
    except Exception:
        log("module scan err %r" % (traceback.format_exc(),))

if genv is None:
    log("NO ENV — abort")
    log("=== done ===")
    flush()
    print("PROBE_DL OK (no env) lines=%d" % (len(_lines),))
    raise SystemExit

log("env type=%s" % (type(genv).__name__,))
status("env found")

# ---------------------------------------------------------------------------
# 1. dump the config values
# ---------------------------------------------------------------------------
log("")
log("=== 1. url / download config ===")
vals = {}
for m in URL_MEMBERS:
    try:
        v = getattr(genv, m, "<missing>")
    except Exception as ex:
        v = "<err %r>" % (ex,)
    vals[m] = v
    if isinstance(v, (list, tuple, set, dict)):
        log("  %-28s %s" % (m, brief(v, 8)))
    else:
        log("  %-28s %s" % (m, t(v, 400)))

log("")
log("  --- extra candidates ---")
try:
    for n in dir(genv):
        ln = n.lower()
        if any(w in ln for w in ("url", "address", "host", "cdn", "download")):
            if n in URL_MEMBERS:
                continue
            try:
                v = getattr(genv, n, None)
            except Exception:
                continue
            if callable(v):
                continue
            if isinstance(v, (str, int, float, bool)) or v is None:
                log("  %-34s %s" % (n, t(v, 240)))
except Exception:
    log("  scan err %r" % (traceback.format_exc(),))

status("config dumped")

# ---------------------------------------------------------------------------
# 2. the queues
# ---------------------------------------------------------------------------
log("")
log("=== 2. queue members ===")
ql = vals.get("download_icon_urls")
pl = vals.get("pre_load_icon_urls")
for name, q in (("download_icon_urls", ql), ("pre_load_icon_urls", pl)):
    log("  %s %s" % (name, brief(q, 10)))
    if isinstance(q, (list, tuple, set)):
        for i, e in enumerate(list(q)[:10]):
            log("    [%d] %s" % (i, t(e, 200)))
    elif isinstance(q, dict):
        for k, v in list(q.items())[:10]:
            log("    %r -> %s" % (k, t(v, 200)))

# is the assignment even possible? probe the class attribute too
for name in ("download_icon_urls", "pre_load_icon_urls"):
    try:
        cls = type(genv)
        log("  class.%s = %s" % (name, t(getattr(cls, name, "<missing>"), 200)))
    except Exception as ex:
        log("  class.%s err %r" % (name, ex))

status("queues inspected")

# ---------------------------------------------------------------------------
# 3. PreLoadIconUrls: what does it enqueue for us
# ---------------------------------------------------------------------------
log("")
log("=== 3. PreLoadIconUrls ===")
before = None
try:
    before = getattr(genv, "download_icon_urls", None)
    before_n = len(before) if hasattr(before, "__len__") else None
    log("  before: len=%s" % (before_n,))
except Exception as ex:
    log("  before err %r" % (ex,))

call("PreLoadIconUrls()", getattr(genv, "PreLoadIconUrls", None))

try:
    after = getattr(genv, "download_icon_urls", None)
    after_n = len(after) if hasattr(after, "__len__") else None
    log("  after: len=%s" % (after_n,))
    if isinstance(after, (list, tuple, set)):
        for i, e in enumerate(list(after)[:12]):
            log("    [%d] %s" % (i, t(e, 200)))
except Exception as ex:
    log("  after err %r" % (ex,))

status("preload done")

# ---------------------------------------------------------------------------
# 4. enqueue our own names, in whatever shape the queue takes
# ---------------------------------------------------------------------------
log("")
log("=== 4. enqueue test names ===")
enq = None
try:
    q = getattr(genv, "download_icon_urls", None)
    log("  queue type=%s" % (type(q).__name__,))
    if isinstance(q, list):
        for i, e in enumerate(list(q)[:12]):
            log("    entry[%d] type=%s %s" % (i, type(e).__name__, t(e, 160)))
        # shape A: plain names
        for n in TEST_NAMES:
            q.append(n)
        enq = "appended names"
        log("  appended %d plain names -> len=%d" % (len(TEST_NAMES), len(q)))
    elif q is not None:
        log("  queue is not a list; cannot append safely")
except Exception:
    log("  enqueue err %r" % (traceback.format_exc(),))

# also try the tuple/dict lane through the public entry points
call("StartDownloadIconUrlsImply(1)", getattr(genv, "StartDownloadIconUrlsImply", None), 1)
call("StartDownLoadIconUrls(1)", getattr(genv, "StartDownLoadIconUrls", None), 1)

status("enqueued: %s" % (enq,))

# ---------------------------------------------------------------------------
# 5. did the cache grow
# ---------------------------------------------------------------------------
log("")
log("=== 5. CloudResCache diff ===")
root = vals.get("cloud_res_dir")
if not isinstance(root, str) or not root:
    root = r"D:\SteamLibrary\steamapps\common\BLOODSTRIKE\LocalData\CloudResCache"
log("  root=%r" % (root,))
base_snap = snapshot_cache(root)
log("  base files=%d" % (len(base_snap),))

new_files = set()
for wait in (2, 4, 8):
    time.sleep(wait)
    snap = snapshot_cache(root)
    delta = snap - base_snap
    log("  +%ds files=%d delta=%d %s" % (wait, len(snap), len(delta), t(sorted(delta)[:12], 400)))
    if delta:
        new_files |= delta
        base_snap = snap

status("cache polled")

# ---------------------------------------------------------------------------
# 6. GetCloudResDirByUrl: learn the url -> path mapping
# ---------------------------------------------------------------------------
log("")
log("=== 6. GetCloudResDirByUrl ===")
gcd = getattr(genv, "GetCloudResDirByUrl", None)
if gcd is not None:
    for u in ("https://example.com/a.png",
              "icon_item_weapon_m4a1_skin_15.png",
              "/icon_item_weapon_m4a1_skin_15.png"):
        call("  GetCloudResDirByUrl(%r)" % (u,), gcd, u)
else:
    log("  <missing>")

# ---------------------------------------------------------------------------
# 7. synthesize the template and try a direct fetch
# ---------------------------------------------------------------------------
log("")
log("=== 7. template synthesis ===")
map_path = r"D:\SteamLibrary\steamapps\common\BLOODSTRIKE\LocalData\Patch\spike_cloud_res.txt"
res_map = {}
try:
    with open(map_path, "r", encoding="utf-8", errors="ignore") as f:
        res_map = json.load(f)
    log("  spike_cloud_res entries=%d" % (len(res_map),))
except Exception as ex:
    log("  map load err %r" % (ex,))

md5s = []
for n in TEST_NAMES:
    v = None
    try:
        v = res_map.get(n)
        if v is None:
            lk = {k.lower(): k for k in res_map}
            v = res_map.get(lk.get(n.lower()))
    except Exception:
        pass
    md5s.append((n, v))
    log("  %s -> %s" % (n, v))

base_urls = []
for m in ("file_http_url", "md5_http_url", "gdl_cloudres_request_address",
          "gdl_spike_cloud_res", "patch_list_url"):
    v = vals.get(m)
    if isinstance(v, str) and v.startswith("http"):
        base_urls.append((m, v.rstrip("/")))
log("  http bases=%s" % (t(base_urls, 600),))

tried = 0
for src, base in base_urls:
    for name, md5 in md5s[:1]:
        if not md5:
            continue
        for cand in ("%s/%s" % (base, md5), "%s/%s" % (base, name)):
            if tried >= 6:
                break
            tried += 1
            log("  --- fetch %s" % (t(cand, 220),))
            try:
                import ssl
                import urllib.request

                ctx = ssl.create_default_context()
                ctx.check_hostname = False
                ctx.verify_mode = ssl.CERT_NONE
                req = urllib.request.Request(cand, headers={
                    "User-Agent": "UnityPlayer/2021.3.45f1",
                    "Accept": "*/*",
                })
                t0 = time.time()
                with urllib.request.urlopen(req, timeout=8, context=ctx) as resp:
                    body = resp.read(400000)
                    log("    %s len=%d %.2fs magic=%r" %
                        (resp.status, len(body), time.time() - t0, body[:8]))
                if body[:4] == b"\x89PNG":
                    log("    PNG")
                elif body[:4] == b"RIFF" and body[8:12] == b"WEBP":
                    log("    WEBP")
                dst = os.path.join(BASE, "probe_dl_%d.bin" % (tried,))
                with open(dst, "wb") as f:
                    f.write(body)
                log("    saved %r" % (dst,))
            except Exception as ex:
                log("    err %r" % (ex,))

status("template tested")

# ---------------------------------------------------------------------------
# 8. summary
# ---------------------------------------------------------------------------
log("")
log("=== summary ===")
for m in ("file_http_url", "md5_http_url", "gdl_cloudres_request_address",
          "gdl_spike_cloud_res", "patch_list_url", "patch_md5_url"):
    log("  %-30s %s" % (m, t(vals.get(m), 300)))
log("  new cache files=%s" % (t(sorted(new_files)[:20], 600),))
log("=== done ===")
flush()
print("PROBE_DL OK lines=%d" % (len(_lines),))
