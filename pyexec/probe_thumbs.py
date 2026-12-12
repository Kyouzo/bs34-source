# End-to-end check of the thumbnail pipeline for the first catalog rows:
# (type, item) -> icon id -> ui_icon_data name -> md5 -> cache/fetch -> file.
# Also drives the real _icon_pump so its trace file explains the live path.
# Trigger: drop probe_thumbs.txt into pyexec/ while the game is running.

import os
import time
import traceback

OUT = []


def w(line):
    OUT.append(str(line))


def flush():
    p = os.path.join(BASE, 'probe_thumbs_out.txt')
    try:
        with open(p, 'w', encoding='utf-8') as f:
            f.write('\n'.join(OUT) + '\n')
    except Exception:
        pass
    for line in OUT:
        print(line)


def safe(label, fn, *a):
    try:
        return fn(*a)
    except Exception as ex:
        w('  %s !! %r' % (label, ex))
        return None


def main():
    w('=== probe_thumbs %s ===' % time.strftime('%Y-%m-%d %H:%M:%S'))
    w('BASE=%r' % BASE)
    import builtins
    w('builtins.genv=%r' % (getattr(builtins, 'genv', None),))
    g = getattr(mod, 'genv', None) or getattr(builtins, 'genv', None)
    w('mod.genv=%r' % (g,))
    table = getattr(g, 'gdl_spike_cloud_res', None)
    try:
        tlen = len(table)
    except Exception:
        tlen = 'n/a'
    w('gdl_spike_cloud_res type=%s len=%s' % (type(table).__name__, tlen))
    w('IPC_DIR=%r ICON_DIR=%r' % (mod.IPC_DIR, mod.ICON_DIR))

    # 1. catalog attributes the pump reads
    try:
        mod._index_item_templates()
    except Exception:
        w('index rebuild FAILED')
        w(traceback.format_exc())
    order = getattr(mod._index_item_templates, 'icon_order', None) or []
    rows = getattr(mod._index_item_templates, 'icon_rows', None) or {}
    w('order=%d rows=%d' % (len(order), len(rows)))
    if order:
        w('  order head=%r' % (order[:6],))
    if rows:
        sample = list(rows.items())[:6]
        w('  rows head=%r' % (sample,))

    # 2. name -> md5
    res = safe('_icon_md5s', mod._icon_md5s)
    exact, lower = res if res else ({}, {})
    w('md5 exact=%d lower=%d cached=%r' % (
        len(exact), len(lower), mod._icon_md5_cache is not None))

    # 2a. live shape of ui_icon_data, the lookup that keeps missing
    try:
        import gclient.data.ui_icon_data as uid
        d = getattr(uid, 'data', None)
        w('ui_icon_data.data type=%s has_get=%s has_data_attr=%s' % (
            type(d).__name__, hasattr(d, 'get'), hasattr(d, 'data')))
        try:
            w('  wrapped .data type=%r' % (type(getattr(d, 'data', None)).__name__,))
        except Exception as ex:
            w('  .data access !! %r' % (ex,))
        try:
            w('  direct get(11705)=%r' % (getattr(d, 'get', lambda k: None)(11705),))
        except Exception as ex:
            w('  direct get !! %r' % (ex,))
        w('  dir=%r' % ([n for n in dir(d) if not n.startswith('__')][:24],))
        try:
            w('  _icon_names(11705)=%r' % (mod._icon_names(11705),))
        except Exception:
            w('  _icon_names raised:')
            w(traceback.format_exc())
    except Exception:
        w('ui_icon_data import FAILED')
        w(traceback.format_exc())

    # 2b. known-good icon ids straight off the live data
    for icon_id in (13341, 11705, 5100100100, 20100004300, 20000000200):
        names = safe('_icon_names', mod._icon_names, icon_id) or ()
        md5 = None
        for cand in names:
            md5 = (exact.get(cand) or lower.get(cand.lower())) if cand else None
            if md5:
                break
        w('  known icon=%r names=%r md5=%r' % (icon_id, names, md5))

    # 3. per-row chain for the first few rows
    for typ, item in order[:6]:
        icon_id = rows.get((typ, item)) or 0
        names = safe('_icon_names', mod._icon_names, icon_id) or ()
        md5 = None
        for cand in names:
            md5 = (exact.get(cand) or lower.get(cand.lower())) if cand else None
            if md5:
                break
        w('  t=%d item=%d icon=%r names=%r md5=%r'
          % (typ, item, icon_id, names, md5))
        w('    diag=%s' % (getattr(mod, '_icon_last_diag', ''),))
        if md5:
            url = mod.ICON_URL_BASE + '/' + md5
            src = safe('_icon_local_cache', mod._icon_local_cache, url)
            w('    cache=%r' % (src,))

    # 4. real pump, 12 ticks at forced timestamps; restore the live gate after
    before = set()
    if os.path.isdir(mod.ICON_DIR):
        before = set(os.listdir(mod.ICON_DIR))
    base_now = time.time() + 1000.0
    for i in range(12):
        try:
            mod._icon_pump(base_now + i * 10.0)
        except Exception:
            w('  pump !!')
            w(traceback.format_exc())
            break
    mod._icon_next_t = 0.0
    after = set()
    if os.path.isdir(mod.ICON_DIR):
        after = set(os.listdir(mod.ICON_DIR))
    new = sorted(after - before)
    w('pump new files=%d of dir=%d' % (len(new), len(after)))
    for fn in new[:12]:
        p = os.path.join(mod.ICON_DIR, fn)
        try:
            w('  %s %d' % (fn, os.path.getsize(p)))
        except OSError:
            w('  %s <gone>' % fn)
    w('counters ok=%d miss=%d fail=%d cursor=%d' % (
        mod._icon_ok, mod._icon_miss, mod._icon_fail, mod._icon_cursor))

    # 5. the pump's own breadcrumb
    try:
        p = getattr(mod, 'ICON_TRACE_PATH', '')
        if p and os.path.isfile(p):
            with open(p, 'r', encoding='utf-8', errors='ignore') as f:
                tail = f.readlines()[-20:]
            w('--- icons_trace tail ---')
            for line in tail:
                w('  ' + line.rstrip())
    except Exception:
        pass

    w('=== done ===')


try:
    main()
except Exception:
    w('FATAL')
    w(traceback.format_exc())
flush()
