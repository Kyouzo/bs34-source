"""Movement features for the in-game Python interpreter.

Runs inside BloodStrike's own Python VM and is driven from cmd.py, the same
way bs_runtime is. Everything here goes through game APIs:

* fly/noclip   - gravity off + one position writer per tick (position stepping
                 ignores collision, so the same code is the noclip)
* speedhack    - the frame's own horizontal delta re-applied with the extra
                 distance, through the position channel
* high jump    - space edge starts a ballistic arc on the same channel
* telekill     - local avatar placed on the nearest living enemy each tick

No cfg writes from here: the overlay owns the shared block. Feature state is
read from the free OPT bits in `reserved`, and a manual override is available
for testing (mv("fly on")). Manual wins; clearing it hands control back to
the OPT bit.
"""

import builtins
import math
import os
import sys
import time
import traceback


# Free bits of Cfg.reserved (see bs_cfg.hpp / bs_runtime.py OPT_TRACK_*).
OPT_MOVE_FLY = 1 << 11
OPT_MOVE_HIGHJUMP = 1 << 12
OPT_MOVE_SPEED = 1 << 14
OPT_MOVE_TELEKILL = 1 << 15

_BITS = {
    "fly": OPT_MOVE_FLY,
    "highjump": OPT_MOVE_HIGHJUMP,
    "speed": OPT_MOVE_SPEED,
    "telekill": OPT_MOVE_TELEKILL,
}

_TUNE = {
    "fly_speed": 10.0,
    "fly_boost": 30.0,
    "jump_vy": 13.0,
    "jump_g": 22.0,
    "speed_mult": 2.0,
    "tk_dist": 250.0,
    "tk_offset": 0.30,
}

_VK = {
    "w": 0x57,
    "a": 0x41,
    "s": 0x53,
    "d": 0x44,
    "space": 0x20,
    "ctrl": 0x11,
    "shift": 0x10,
}

_STATE = {}
for _n in _BITS:
    _STATE[_n] = {"manual": None, "applied": False, "orig": {}, "restore_first": False}

_LAST_ERR = ""
_LAST_LOG = 0.0
_LAST_LOG_MSG = ""
_STATUS_T = 0.0
_REG_EPOCH = None
_TICK = None
_PREV_SPACE = False
# Per-feature tick state. Position writing is the only channel proven to move
# the body, so speed, jump and dive all ride it instead of the velocity/motion
# APIs that the controller ignores or overwrites.
_SPEED_LAST = None
_JUMP = None
_PREV_EPOCH = None
_CTRL_CACHE = None
_CTRL_PATH = ""
_PREV_AV = None
# One-shot self test: teleport up 1.2 m, read it back, put the avatar where it
# was. Proves whether any position writer reaches the engine without flying.
_PROBE = None
# Set when the sweep finished without a verified writer: from then on the
# position writers are dead ends and the features use their velocity paths
# instead of writing into mirrors that accept and ignore values.
_PROBE_DONE = False

# Writer probe: one writer is used at a time, verified by watching the avatar
# position answer a write. A wrong candidate (camera ctrl, server RPC stub) is
# dropped after its target is not reached and the next one is tried.
_WRITER = {
    "committed": None,
    "idx": 0,
    "owner": None,
    "target": None,
    "cand": None,
    "t": 0.0,
}


def _rt():
    m = sys.modules.get("bs_runtime")
    if m is None:
        try:
            import bs_runtime as m
        except Exception:
            return None
    return m


def _ipc_dir():
    rt = _rt()
    d = getattr(rt, "IPC_DIR", None) if rt is not None else None
    if d:
        return d
    here = os.path.dirname(os.path.abspath(globals().get("__file__") or "."))
    cand = os.path.abspath(os.path.join(here, "..", "ipc"))
    try:
        os.makedirs(cand, exist_ok=True)
    except Exception:
        pass
    return cand


def _log(msg):
    global _LAST_ERR, _LAST_LOG, _LAST_LOG_MSG
    text = str(msg)[:1200]
    now = time.time()
    _LAST_ERR = text
    if text == _LAST_LOG_MSG and now - _LAST_LOG < 10.0:
        return
    if now - _LAST_LOG < 0.5:
        return
    _LAST_LOG = now
    _LAST_LOG_MSG = text
    try:
        path = os.path.join(_ipc_dir(), "move_err.txt")
        try:
            if os.path.getsize(path) > 1024 * 1024:
                os.remove(path)
        except Exception:
            pass
        with open(path, "a", encoding="utf-8", errors="replace") as f:
            f.write(time.strftime("%H:%M:%S ") + text + "\n")
    except Exception:
        pass


def _epoch():
    return int(getattr(builtins, "_m_frame_epoch", 0) or 0)


def _write_text(name, text):
    path = os.path.join(_ipc_dir(), name)
    tmp = "%s.tmp.%d" % (path, time.time_ns())
    try:
        with open(tmp, "w", encoding="utf-8", errors="replace") as f:
            f.write(text)
        os.replace(tmp, path)
        return True
    except Exception:
        try:
            os.remove(tmp)
        except Exception:
            pass
        return False


def _cfg():
    rt = _rt()
    if rt is None:
        return None
    try:
        cfg = rt._read_cfg()
        if int(cfg[rt.IDX_MAGIC]) != int(rt.CFG_MAGIC):
            return None
        return cfg
    except Exception:
        return None


def _opt_on(name, cfg):
    manual = _STATE[name]["manual"]
    if manual is not None:
        return bool(manual)
    if cfg is None:
        return False
    rt = _rt()
    if rt is None:
        return False
    try:
        return bool(int(cfg[rt.IDX_OPTIONS]) & _BITS[name])
    except Exception:
        return False


def _key(vk):
    rt = _rt()
    if rt is None:
        return False
    try:
        return bool(rt._poll_input_keystate(vk))
    except Exception:
        return False


def _v3(v):
    rt = _rt()
    if rt is not None:
        try:
            return rt._v3(v)
        except Exception:
            pass
    try:
        from MType import Vector3

        return Vector3(float(v[0]), float(v[1]), float(v[2]))
    except Exception:
        return (float(v[0]), float(v[1]), float(v[2]))


def _vec(v):
    rt = _rt()
    if rt is not None:
        try:
            return rt._vec(v)
        except Exception:
            pass
    return None


def _dist(a, b):
    return math.sqrt(
        (a[0] - b[0]) * (a[0] - b[0])
        + (a[1] - b[1]) * (a[1] - b[1])
        + (a[2] - b[2]) * (a[2] - b[2])
    )


def _norm(v):
    n = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if n < 1e-9:
        return (0.0, 0.0, 0.0)
    return (v[0] / n, v[1] / n, v[2] / n)


def _pos(obj):
    if obj is None:
        return None
    for name in ("position", "pos", "Position", "GetPosition"):
        try:
            v = getattr(obj, name, None)
            if v is None:
                continue
            if callable(v):
                v = v()
            t = _vec(v)
            if t is not None:
                return t
        except Exception:
            continue
    return None


def _model_of(av):
    """The avatar's model member.

    Gameplay objects answer unknown attribute names with a fabricated callable
    proxy, so a callable here is not a model.
    """
    if av is None:
        return None
    try:
        m = getattr(av, "model", None)
    except Exception:
        return None
    if m is None or callable(m):
        return None
    return m


def _ientity_of(av):
    """The engine entity behind the model (game code: `self.model.model`)."""
    m = _model_of(av)
    if m is None:
        return None
    try:
        e = getattr(m, "model", None)
    except Exception:
        return None
    if e is None or callable(e):
        return None
    return e


def _charctrl_of(av):
    """The physics controller the game itself drives.

    cimp_combat_unit reads `self.model.charctrl`; the engine entity exposes the
    same component as `.CharCtrl`. Both are runtime-assigned, which is why the
    SDK classes do not declare them.
    """
    m = _model_of(av)
    if m is not None:
        try:
            c = getattr(m, "charctrl", None)
        except Exception:
            c = None
        if c is not None and not callable(c):
            return c, "model.charctrl"
    e = _ientity_of(av)
    if e is not None:
        try:
            c = getattr(e, "CharCtrl", None)
        except Exception:
            c = None
        if c is not None and not callable(c):
            return c, "model.model.CharCtrl"
    return None, ""


def _transform_pos(av):
    """Translation of the entity transform: the engine's own idea of position."""
    e = _ientity_of(av)
    if e is None:
        return None
    try:
        mat = getattr(e, "Transform", None)
    except Exception:
        return None
    if mat is None or callable(mat):
        return None
    for name in ("translation", "transform_p"):
        try:
            v = getattr(mat, name, None)
        except Exception:
            continue
        if v is None:
            continue
        if callable(v):
            try:
                v = v()
            except Exception:
                continue
        t = _vec(v)
        if t is not None:
            return t
    # Matrix4x3 keeps the translation in the last row.
    try:
        return (float(mat.m30), float(mat.m31), float(mat.m32))
    except Exception:
        return None


def _pos_of(av):
    """Engine-truth position of the local avatar.

    The gameplay `position` field lags the controller and survives a rejected
    write, so it is the last resort: reading it first would make a dead writer
    look alive and defeat the probe.
    """
    if av is None:
        return None
    ctrl, _ = _charctrl_of(av)
    if ctrl is not None:
        for name in ("Pos", "PosLocal"):
            try:
                v = getattr(ctrl, name, None)
            except Exception:
                continue
            if v is None or callable(v):
                continue
            t = _vec(v)
            if t is not None:
                return t
    p = _transform_pos(av)
    if p is not None:
        return p
    m = _model_of(av)
    if m is not None:
        try:
            v = getattr(m, "position", None)
            if v is not None and not callable(v):
                t = _vec(v)
                if t is not None:
                    return t
        except Exception:
            pass
    return _pos(av)


def _probe_read(av):
    """Independent position read for the writer probe.

    `ctrl.Pos` can be a plain mirror of the last assignment: writing it and
    reading it back would make a dead writer look alive and commit a phantom.
    The entity transform only moves when the write reaches the engine, so it
    is the probe's read channel; `_pos_of` stays the fallback.
    """
    t = _transform_pos(av)
    if t is not None:
        return t
    return _pos_of(av)


def _yaw_of(av):
    """Current facing, so position writers that also set rotation keep it."""
    if av is None:
        return 0.0
    ctrl, _ = _charctrl_of(av)
    for obj in (ctrl, _model_of(av), av):
        if obj is None:
            continue
        for name in ("yaw", "Yaw", "GetYaw", "facing", "GetFacing"):
            try:
                v = getattr(obj, name, None)
                if v is None:
                    continue
                if callable(v):
                    v = v()
                f = float(v)
                if f == f:
                    return f
            except Exception:
                continue
    return 0.0


def _local_avatar():
    g = getattr(builtins, "genv", None)
    if g is None:
        return None
    rt = _rt()
    if rt is None:
        return None
    try:
        av, _, _, _ = rt._local()
        return av
    except Exception:
        return None


def _cam_forward():
    rt = _rt()
    if rt is None:
        return None
    try:
        cam = rt._get_cam()
        if cam is None:
            return None
        d = rt._cam_dir(cam)
        t = _vec(d)
        if t is None:
            return None
        return _norm(t)
    except Exception:
        return None


def _ctrl_for(av):
    """Find the avatar's engine character controller.

    Primary path is the one the game itself uses: `model.charctrl`, then the
    entity's `.CharCtrl`. The heuristics below stay as a fallback for other
    avatar classes. Anything callable is rejected: gameplay objects answer
    unknown names with a fabricated callable proxy, which is what produced the
    phantom writers earlier.
    """
    global _CTRL_CACHE, _CTRL_PATH
    if av is None:
        return None
    c = _CTRL_CACHE
    if c is not None and c[0] is av:
        return c[1]

    ctrl, path = _charctrl_of(av)
    if ctrl is not None:
        _CTRL_CACHE = (av, ctrl)
        _CTRL_PATH = path
        return ctrl

    seen = set()
    hits = []

    def take(p, obj):
        if obj is None or callable(obj) or id(obj) in seen:
            return
        seen.add(id(obj))
        hits.append((p, obj))

    try:
        take("av.CharCtrl", getattr(av, "CharCtrl", None))
    except Exception:
        pass
    try:
        take("av.char_ctrl", getattr(av, "char_ctrl", None))
    except Exception:
        pass
    for an in ("entity", "_entity", "engine_entity", "proxy"):
        try:
            ent = getattr(av, an, None)
            if ent is not None and not callable(ent):
                take("av.%s.CharCtrl" % an, getattr(ent, "CharCtrl", None))
        except Exception:
            pass
    for fn in ("GetEntity", "GetEngineEntity"):
        try:
            f = getattr(av, fn, None)
            if not callable(f):
                continue
            got = f()
            if got is None or callable(got):
                continue
            take("av.%s()" % fn, got)
            take("av.%s().CharCtrl" % fn, getattr(got, "CharCtrl", None))
        except Exception:
            pass
    try:
        model = _model_of(av)
        if model is not None:
            take("model.CharCtrl", getattr(model, "CharCtrl", None))
            f = getattr(model, "GetCharCtrl", None)
            if callable(f):
                try:
                    got = f()
                    if got is not None and not callable(got):
                        take("model.GetCharCtrl()", got)
                except Exception:
                    pass
    except Exception:
        pass

    for path, obj in hits:
        try:
            if not any(
                hasattr(obj, n)
                for n in ("TeleportTo", "Pos", "SetPosition", "SetPos", "SetTransform")
            ):
                continue
        except Exception:
            continue
        _CTRL_CACHE = (av, obj)
        _CTRL_PATH = path
        return obj

    _CTRL_CACHE = (av, None)
    _CTRL_PATH = ""
    return None


def _cand_list(av, ctrl, model=None):
    """Ordered position writers, most trustworthy first.

    Property setters come before natives whose arity is unrecovered: a wrong
    argument count raises and the probe burns a pass on it. The gameplay
    `av_transform`/`av_position`/`av_attr` candidates are gone on purpose -
    they were fabricated callables, never writers.
    """
    cands = []
    if model is None:
        model = _model_of(av)
    if ctrl is not None:
        try:
            if hasattr(ctrl, "Pos"):
                cands.append(("ctrl_pos", ctrl))
        except Exception:
            pass
        try:
            if callable(getattr(ctrl, "TeleportTo", None)):
                cands.append(("ctrl_teleport", ctrl))
                cands.append(("ctrl_teleport_yaw", ctrl))
        except Exception:
            pass
        try:
            if callable(getattr(ctrl, "SetPosition", None)):
                cands.append(("ctrl_setposition", ctrl))
        except Exception:
            pass
        try:
            if callable(getattr(ctrl, "SetPos", None)):
                cands.append(("ctrl_setpos", ctrl))
        except Exception:
            pass
        try:
            if callable(getattr(ctrl, "SetWorldPose", None)):
                cands.append(("ctrl_worldpose", ctrl))
        except Exception:
            pass
    ent = _ientity_of(av)
    if ent is not None:
        cands.append(("ientity_transform", ent))
    if model is not None:
        try:
            if callable(getattr(model, "SetTransformWithAttachmentsImmediately", None)):
                cands.append(("model_transform", model))
        except Exception:
            pass
        try:
            if hasattr(model, "position"):
                cands.append(("model_attr", model))
        except Exception:
            pass
    return cands


def _make_transform(v3, yaw):
    """Build the Matrix4x3 the model writer expects, translation + yaw.

    The factories may be static or bound to an instance and may want the
    Vector3 object or a plain tuple, so every shape is tried once.
    """
    from MType import Matrix4x3

    tup = (float(v3[0]), float(v3[1]), float(v3[2]))
    payloads = [tup]
    try:
        vec = _v3(v3)
        if vec is not tup:
            payloads.insert(0, vec)
    except Exception:
        pass

    inst = None
    try:
        inst = Matrix4x3()
    except Exception:
        inst = None
    for fn in ("from_translation_pitch_yaw_roll", "from_translation"):
        args_of = (
            (lambda p: (p, 0.0, float(yaw), 0.0))
            if fn.endswith("roll")
            else (lambda p: (p,))
        )
        for base in (Matrix4x3, inst):
            if base is None:
                continue
            f = getattr(base, fn, None)
            if not callable(f):
                continue
            for p in payloads:
                try:
                    return f(*args_of(p))
                except Exception:
                    continue
    raise RuntimeError("Matrix4x3 has no translation factory")


def _invoke(kind, obj, v3, yaw):
    if kind == "ctrl_pos":
        obj.Pos = v3
        return True
    if kind == "ctrl_teleport":
        obj.TeleportTo(v3)
        return True
    if kind == "ctrl_teleport_yaw":
        obj.TeleportTo(v3, float(yaw))
        return True
    if kind == "ctrl_setposition":
        obj.SetPosition(v3)
        return True
    if kind == "ctrl_setpos":
        obj.SetPos(v3)
        return True
    if kind == "ctrl_worldpose":
        obj.SetWorldPose(_make_transform(v3, yaw))
        return True
    if kind == "ientity_transform":
        obj.Transform = _make_transform(v3, yaw)
        return True
    if kind == "model_transform":
        obj.SetTransformWithAttachmentsImmediately(_make_transform(v3, yaw))
        return True
    if kind == "model_attr":
        obj.position = v3
        return True
    return False


def _reset_writer():
    _WRITER["committed"] = None
    _WRITER["idx"] = 0
    _WRITER["owner"] = None
    _WRITER["target"] = None
    _WRITER["cand"] = None
    _WRITER["t"] = 0.0


def _verify_writer(av):
    """Watch whether the last unverified write actually moved the avatar."""
    if _WRITER["committed"] is not None or _WRITER["target"] is None:
        return
    if _WRITER["owner"] != id(av):
        _reset_writer()
        return
    p = _pos_of(av)
    if p is None:
        return
    if _dist(p, _WRITER["target"]) <= 1.5:
        _WRITER["committed"] = _WRITER["cand"]
    elif time.time() - _WRITER["t"] > 0.35:
        cands = _cand_list(av, _ctrl_for(av))
        if _WRITER["idx"] < len(cands) - 1:
            _WRITER["idx"] += 1
        _WRITER["target"] = None
        _WRITER["cand"] = None
        _WRITER["t"] = 0.0


def _move_to(av, ctrl, pos, yaw=0.0):
    """Write one position through the current best writer."""
    if av is None or pos is None:
        return False
    if _WRITER["owner"] is not None and _WRITER["owner"] != id(av):
        _reset_writer()
    _WRITER["owner"] = id(av)

    if _WRITER["committed"] is not None:
        kind, obj = _WRITER["committed"]
        try:
            return _invoke(kind, obj, _v3(pos), yaw)
        except Exception:
            _reset_writer()

    if _PROBE_DONE:
        return False
    cands = _cand_list(av, ctrl)
    if not cands:
        return False
    idx = min(_WRITER["idx"], len(cands) - 1)
    kind, obj = cands[idx]
    try:
        ok = _invoke(kind, obj, _v3(pos), yaw)
    except Exception:
        ok = False
    if ok:
        _WRITER["cand"] = cands[idx]
        _WRITER["target"] = pos
        # Stamp the candidate's first write only: the timeout measures how long
        # this writer has been failing, not how long ago we last wrote.
        if not _WRITER["t"]:
            _WRITER["t"] = time.time()
    else:
        if idx < len(cands) - 1:
            _WRITER["idx"] += 1
        _WRITER["t"] = 0.0
    return ok


def _vel(ctrl):
    if ctrl is None:
        return None
    for name in ("GetLinearVel", "LinearVel", "GetRealVel", "RealVel"):
        try:
            v = getattr(ctrl, name, None)
            if v is None:
                continue
            if callable(v):
                v = v()
            t = _vec(v)
            if t is not None:
                return t
        except Exception:
            continue
    return None


def _set_vel(ctrl, v):
    if ctrl is None:
        return False
    v3 = _v3(v)
    try:
        f = getattr(ctrl, "SetLinearVel", None)
        if callable(f):
            f(v3)
            return True
    except Exception:
        pass
    try:
        ctrl.LinearVel = v3
        return True
    except Exception:
        return False


def _gravity(ctrl, model, on):
    if model is not None:
        try:
            model.ApplyGravity(bool(on))
        except Exception:
            pass
    if ctrl is None:
        return
    try:
        if on:
            gs = _STATE["fly"]["orig"].get("gravity_scale")
            if gs is not None:
                ctrl.GravityScale = gs
            st = _STATE["fly"]["orig"].get("stick")
            if st is not None:
                ctrl.EnableStickToGround = st
        else:
            try:
                _STATE["fly"]["orig"]["gravity_scale"] = getattr(
                    ctrl, "GravityScale", None
                )
            except Exception:
                pass
            try:
                _STATE["fly"]["orig"]["stick"] = getattr(
                    ctrl, "EnableStickToGround", None
                )
            except Exception:
                pass
            ctrl.GravityScale = 0.0
            ctrl.EnableStickToGround = False
    except Exception:
        pass


def _apply(name, av, ctrl, model, on):
    global _SPEED_LAST, _JUMP
    st = _STATE[name]
    if on == st["applied"]:
        return
    try:
        if name == "fly":
            _gravity(ctrl, model, not on)
            if on:
                _reset_writer()
        elif name == "speed":
            # Speed rides the position delta every tick; nothing to apply.
            _SPEED_LAST = None
        elif name == "highjump":
            if not on:
                _JUMP = None
        elif name == "telekill":
            if on:
                _reset_writer()
        st["applied"] = bool(on)
    except Exception:
        _log("apply %s: %s" % (name, traceback.format_exc()))


def _enabled(name, cfg):
    return _opt_on(name, cfg)


def _fly_tick(av, ctrl, model, dt):
    fwd = _cam_forward()
    if fwd is None:
        fwd = (0.0, 0.0, 1.0)
    right = _norm((fwd[2], 0.0, -fwd[0]))

    ay = (1.0 if _key(_VK["w"]) else 0.0) - (1.0 if _key(_VK["s"]) else 0.0)
    ax = (1.0 if _key(_VK["d"]) else 0.0) - (1.0 if _key(_VK["a"]) else 0.0)
    az = (1.0 if _key(_VK["space"]) else 0.0) - (1.0 if _key(_VK["ctrl"]) else 0.0)

    d = _norm(
        (
            fwd[0] * ay + right[0] * ax,
            fwd[1] * ay + az,
            fwd[2] * ay + right[2] * ax,
        )
    )
    moving = d[0] or d[1] or d[2]
    speed = float(_TUNE["fly_boost"] if _key(_VK["shift"]) else _TUNE["fly_speed"])

    p = _pos_of(av)
    if p is None:
        return
    yaw = _yaw_of(av)
    if moving:
        target = (p[0] + d[0] * speed * dt, p[1] + d[1] * speed * dt, p[2] + d[2] * speed * dt)
        if not _move_to(av, ctrl, target, yaw):
            _set_vel(ctrl, (d[0] * speed, d[1] * speed, d[2] * speed))
    else:
        _move_to(av, ctrl, p, yaw)
        _set_vel(ctrl, (0.0, 0.0, 0.0))


def _speed_tick(av, ctrl, dt):
    """Amplify the movement the controller already produced this frame.

    The controller ignores a written LinearVel and overwrites MotionScale, but
    it does honour a position write. So the frame's own horizontal delta is
    measured and re-applied with the extra distance: the result is real motion
    through the engine's channel rather than a velocity the physics step drops.
    """
    global _SPEED_LAST
    p = _pos_of(av)
    if p is None:
        return
    last = _SPEED_LAST
    _SPEED_LAST = p
    if last is None:
        return
    dx = p[0] - last[0]
    dz = p[2] - last[2]
    h = math.sqrt(dx * dx + dz * dz)
    # Below the noise floor is standing still; above the cap is a teleport,
    # not locomotion, and amplifying it would fling the body across the map.
    if h <= 1e-4 or h >= 2.0:
        return
    mult = float(_TUNE["speed_mult"])
    if mult <= 1.0:
        return
    k = mult - 1.0
    target = (p[0] + dx * k, p[1], p[2] + dz * k)
    if _move_to(av, ctrl, target, _yaw_of(av)):
        # Next frame measures from the intended point, so the extra distance
        # this write added is never counted a second time.
        _SPEED_LAST = target


def _jump_tick(av, ctrl, dt):
    """Space edge starts a ballistic arc written through the position channel."""
    global _PREV_SPACE, _JUMP
    space = _key(_VK["space"])
    edge = space and not _PREV_SPACE
    _PREV_SPACE = space

    p = _pos_of(av)
    if p is None:
        return

    if edge and _JUMP is None:
        _JUMP = {"vy": float(_TUNE["jump_vy"]), "y0": float(p[1]), "t": 0.0}

    j = _JUMP
    if j is None:
        return

    j["t"] += dt
    if j["t"] > 3.0:
        _JUMP = None
        return

    j["vy"] -= float(_TUNE["jump_g"]) * dt
    y = float(p[1]) + j["vy"] * dt
    # Landed: the arc came back down to the launch height while descending.
    if j["vy"] < 0.0 and y <= j["y0"]:
        _JUMP = None
        return
    _move_to(av, ctrl, (p[0], y, p[2]), _yaw_of(av))


def _team_of(av):
    rt = _rt()
    if rt is None:
        return None
    try:
        return rt._team_id(av)
    except Exception:
        return None


def _tk_target(av, lpos):
    rt = _rt()
    g = getattr(builtins, "genv", None)
    if rt is None or g is None:
        return None
    space = getattr(g, "space", None)
    if space is None:
        return None
    try:
        ents = rt._collect_space_entities(space)
    except Exception:
        return None
    team = _team_of(av)
    maxd = float(_TUNE["tk_dist"])
    best = None
    bd = 1e18
    for e in ents:
        try:
            if e is av:
                continue
            if not rt._is_combat(e):
                continue
            if not rt._alive(e) or rt._is_dying(e):
                continue
            if team is not None:
                et = rt._team_id(e)
                if et is not None and et == team:
                    continue
            p = _pos(e)
            if p is None:
                continue
            d = _dist(p, lpos)
            if d > maxd:
                continue
            if d < bd:
                bd = d
                best = (e, p)
        except Exception:
            continue
    return best


def _tk_tick(av, ctrl, lpos):
    hit = _tk_target(av, lpos)
    if hit is None:
        return
    _e, tpos = hit
    dx = lpos[0] - tpos[0]
    dz = lpos[2] - tpos[2]
    n = math.sqrt(dx * dx + dz * dz)
    off = float(_TUNE["tk_offset"])
    if n < 1e-4:
        dest = (tpos[0] + off, tpos[1], tpos[2])
    else:
        dest = (tpos[0] + dx / n * off, tpos[1], tpos[2] + dz / n * off)
    yaw = math.atan2(tpos[0] - dest[0], tpos[2] - dest[2])
    if _move_to(av, ctrl, dest, yaw):
        _set_vel(ctrl, (0.0, 0.0, 0.0))


def _probe_tick(av, ctrl):
    """Sweep the position writers: write, read back over two frames, undo.

    Two reads, not one: a writer the engine applies and the server rejects
    shows a displacement on the first frame and a snap back on the second.
    The candidate that actually moved the avatar is committed so the features
    work without a second pass.
    """
    global _PROBE
    st = _PROBE
    if st is None:
        return
    yaw = _yaw_of(av)
    if st["stage"] == 0:
        src = _probe_read(av)
        if src is None:
            _write_text("move_probe.txt", "probe: no avatar position\n")
            _PROBE = None
            return
        st["from"] = src
        # 3.0 m, not 1.2: the writer verify gate is 1.5 m, and a 1.2 m no-op
        # would read as a successful commit.
        st["target"] = (src[0], src[1] + 3.0, src[2])
        st["cands"] = list(_cand_list(av, ctrl))
        st["i"] = 0
        st["results"] = []
        st["phase"] = "write"
        st["stage"] = 1
        return
    if st["stage"] == 1:
        i = st["i"]
        cands = st["cands"]
        if i >= len(cands):
            _probe_finish(av, ctrl, yaw)
            return
        kind, obj = cands[i]
        phase = st["phase"]
        if phase == "write":
            st["call_ok"] = False
            st.pop("err", None)
            try:
                st["call_ok"] = bool(_invoke(kind, obj, _v3(st["target"]), yaw))
            except Exception as ex:
                st["err"] = "%s: %s" % (type(ex).__name__, ex)
            st["phase"] = "read1"
            return
        p = _probe_read(av)
        if phase == "read1":
            st["dy1"] = None if p is None else p[1] - st["from"][1]
            st["phase"] = "read2"
            return
        dy2 = None if p is None else p[1] - st["from"][1]
        st["results"].append(
            (kind, st.get("call_ok"), _r4(st.get("dy1")), _r4(dy2), st.get("err", ""))
        )
        st["i"] = i + 1
        st["phase"] = "write"
        return
    _probe_finish(av, ctrl, yaw)


def _probe_finish(av, ctrl, yaw):
    """Restore the avatar through the writer that worked and publish results."""
    global _PROBE, _PROBE_DONE
    st = _PROBE
    if st is None:
        return
    from_p = st["from"]
    results = st.get("results", [])
    win = None
    for kind, _ok, _dy1, dy2, _err in results:
        if dy2 is not None and abs(dy2) > 1.0:
            win = kind
            break

    committed = None
    if win is not None:
        for kind, obj in st.get("cands", ()):
            if kind == win:
                committed = (kind, obj)
                break
    if committed is not None:
        _WRITER["owner"] = id(av)
        _WRITER["committed"] = committed
        _WRITER["cand"] = None
        _WRITER["target"] = None
        _WRITER["t"] = 0.0
        try:
            _invoke(committed[0], committed[1], _v3(from_p), yaw)
        except Exception:
            _reset_writer()
    else:
        _reset_writer()
        _move_to(av, ctrl, from_p, yaw)

    p = _probe_read(av)
    back = None if p is None else _dist(p, from_p)
    # The gameplay `position` is the other channel: if it moved while the
    # engine truth did not, the writer targets the mirror, not the body.
    alt = None
    m = _model_of(av)
    if m is not None:
        try:
            v = getattr(m, "position", None)
            if v is not None and not callable(v):
                t = _vec(v)
                if t is not None:
                    alt = _dist(t, from_p)
        except Exception:
            pass
        try:
            m.position = _v3(from_p)
        except Exception:
            pass
    lines = [
        "probe winner=%r back_to_origin=%r gameplay_delta=%r ctrl=%s"
        % (win, _r4(back), _r4(alt), _CTRL_PATH or "-")
    ]
    lines.append("probe cands=%r" % ([c[0] for c in st.get("cands", ())],))
    for idx, (kind, ok, dy1, dy2, err) in enumerate(results):
        lines.append(
            "probe %d %s call_ok=%r dy1=%r dy2=%r err=%s"
            % (idx, kind, ok, dy1, dy2, err or "")
        )
    _write_text("move_probe.txt", "\n".join(lines) + "\n")
    _PROBE_DONE = True
    _PROBE = None


def _r4(v):
    return None if v is None else round(float(v), 4)


def _transition(cfg, av, ctrl, model):
    for name in _BITS:
        on = _enabled(name, cfg)
        if on != _STATE[name]["applied"]:
            _apply(name, av, ctrl, model, on)


def _tick(dt):
    global _PREV_EPOCH, _STATUS_T, _PREV_AV
    global _SPEED_LAST, _JUMP
    try:
        if _epoch() != _PREV_EPOCH:
            _PREV_EPOCH = _epoch()
            _CTRL_CACHE = None
            _SPEED_LAST = None
            _JUMP = None
            _reset_writer()
        g = getattr(builtins, "genv", None)
        if g is None:
            return
        rt = _rt()
        if rt is None:
            return
        d = float(dt) if isinstance(dt, (int, float)) and 0.0 < float(dt) < 0.5 else 1.0 / 60.0

        av = _local_avatar()
        if av is None:
            return

        # Scene change / respawn: originals belonged to the old controller, so
        # the features are re-applied against the new one instead of restoring
        # stale values onto it.
        if _PREV_AV is None or _PREV_AV[1] is not av:
            if _PREV_AV is not None:
                for name in _BITS:
                    _STATE[name]["applied"] = False
                    _STATE[name]["orig"].clear()
                    _STATE[name]["restore_first"] = False
            _PREV_AV = (id(av), av)
            _SPEED_LAST = None
            _JUMP = None
            _reset_writer()

        if bool(getattr(g, "is_in_hall", True)):
            for name in _BITS:
                if _STATE[name]["applied"]:
                    _apply(name, av, None, None, False)
            # Keep the status file alive in the hall: it is the only proof the
            # tick is registered short of entering a match.
            now = time.time()
            if now - _STATUS_T >= 2.0:
                _STATUS_T = now
                _write_text("move_status.txt", _status_text(av, None, _cfg()))
            return

        cfg = _cfg()
        ctrl = _ctrl_for(av)
        model = _model_of(av)

        if _PROBE is not None:
            _probe_tick(av, ctrl)
            return

        _verify_writer(av)
        _transition(cfg, av, ctrl, model)

        lpos = _pos_of(av)
        if lpos is None:
            return

        # One positional owner per tick: fly and telekill both steer the body
        # directly, so the displacement features only run when neither is on.
        if _STATE["fly"]["applied"]:
            _fly_tick(av, ctrl, model, d)
        elif _STATE["telekill"]["applied"]:
            _tk_tick(av, ctrl, lpos)
        else:
            if _STATE["highjump"]["applied"]:
                _jump_tick(av, ctrl, d)
            if _STATE["speed"]["applied"]:
                _speed_tick(av, ctrl, d)

        now = time.time()
        if now - _STATUS_T >= 2.0:
            _STATUS_T = now
            _write_text("move_status.txt", _status_text(av, ctrl, cfg))
    except Exception:
        _log(traceback.format_exc())


def _status_text(av, ctrl, cfg):
    p = _pos_of(av)
    lines = ["mv epoch=%r tick=%r cfg=%r" % (_epoch(), _TICK is not None, cfg is not None)]
    lines.append(
        "av=%r id=%r team=%r pos=%r" % (av, getattr(av, "id", None), _team_of(av), p)
    )
    lines.append("ctrl=%s %r" % (_CTRL_PATH or "-", ctrl))
    w = _WRITER["committed"] or _WRITER["cand"]
    lines.append(
        "writer=%r idx=%d probe_done=%r"
        % (w[0] if w else None, _WRITER["idx"], _PROBE_DONE)
    )
    for name in _BITS:
        st = _STATE[name]
        lines.append(
            "%-9s opt=%r manual=%r applied=%r"
            % (name, _opt_on(name, cfg) if st["manual"] is None else None,
               st["manual"], st["applied"])
        )
    lines.append("err=%s" % (_LAST_ERR.splitlines()[-1] if _LAST_ERR else ""))
    return "\n".join(lines) + "\n"


def start():
    """Register the story tick. Safe to call on every cmd.py execution."""
    global _TICK, _REG_EPOCH, _PREV_EPOCH
    if _TICK is None:
        _TICK = _tick
        # Engine-style name: StoryTick logs its entries, and an `_tick` in the
        # list reads like a debug leftover.
        _TICK.__name__ = "OnCharacterPostUpdate"
        _TICK.__qualname__ = "OnCharacterPostUpdate"
    gen = _epoch()
    prev = getattr(builtins, "_bs_move_tick", None)
    if _REG_EPOCH == gen and prev is _TICK:
        return True
    try:
        from gclient.framework.util.story_tick import StoryTick

        st = StoryTick()
    except Exception:
        _log("start: %s" % traceback.format_exc())
        return False
    if prev is not None:
        try:
            st.Remove(prev)
        except Exception:
            pass
    try:
        st.Add(_TICK, 0)
    except Exception:
        _log("start add: %s" % traceback.format_exc())
        return False
    builtins._bs_move_tick = _TICK
    _REG_EPOCH = gen
    _PREV_EPOCH = gen
    return True


def stop():
    """Unregister and restore everything the module changed."""
    global _TICK, _REG_EPOCH
    try:
        from gclient.framework.util.story_tick import StoryTick

        StoryTick().Remove(_TICK)
    except Exception:
        pass
    try:
        av = _local_avatar()
        for name in _BITS:
            if _STATE[name]["applied"]:
                _apply(name, av, _ctrl_for(av), _model_of(av), False)
    except Exception:
        _log("stop: %s" % traceback.format_exc())
    try:
        if getattr(builtins, "_bs_move_tick", None) is _TICK:
            delattr(builtins, "_bs_move_tick")
    except Exception:
        pass
    _REG_EPOCH = None
    return True


def status():
    cfg = _cfg()
    av = _local_avatar()
    ctrl = _ctrl_for(av) if av is not None else None
    text = _status_text(av, ctrl, cfg)
    _write_text("move_status.txt", text)
    return {
        "epoch": _epoch(),
        "registered": _TICK is not None and getattr(builtins, "_bs_move_tick", None) is _TICK,
        "ctrl": _CTRL_PATH or None,
        "writer": (_WRITER["committed"] or _WRITER["cand"] or (None, None))[0],
        "pos": _pos_of(av),
        "features": {n: dict(_STATE[n]) for n in _BITS},
        "error": _LAST_ERR,
    }


def diag():
    """Dump the attribute chain the writer probe depends on."""
    av = _local_avatar()
    ctrl = _ctrl_for(av) if av is not None else None
    out = [_status_text(av, ctrl, _cfg())]
    out.append("av=%r" % (av,))
    model = _model_of(av)
    ent = _ientity_of(av)
    cc, cc_path = _charctrl_of(av)
    out.append(
        "model=%r type=%s" % (model, type(model).__name__ if model is not None else "-")
    )
    out.append(
        "entity=%r type=%s" % (ent, type(ent).__name__ if ent is not None else "-")
    )
    out.append(
        "charctrl=%r type=%s path=%r ctrl_path=%r"
        % (cc, type(cc).__name__ if cc is not None else "-", cc_path, _CTRL_PATH or "-")
    )
    for tag, obj in (("model", model), ("entity", ent), ("charctrl", cc)):
        if obj is None:
            continue
        try:
            names = [
                n
                for n in dir(obj)
                if any(k in n.lower() for k in ("pos", "transform", "charctrl", "model", "yaw"))
            ]
        except Exception:
            names = []
        try:
            d = getattr(obj, "__dict__", None)
            keys = list(d.keys())[:40] if isinstance(d, dict) else []
        except Exception:
            keys = []
        out.append("%s names=%r" % (tag, names[:40]))
        out.append("%s keys=%r" % (tag, keys))
    try:
        if ctrl is not None and callable(getattr(ctrl, "GetEntity", None)):
            out.append("ctrl entity=%r" % (ctrl.GetEntity(),))
    except Exception as ex:
        out.append("ctrl entity err %r" % (ex,))
    try:
        out.append(
            "model gravity=%r speeddata=%r"
            % (getattr(model, "ApplyGravity", None), getattr(model, "GetMoveSpeedData", None))
        )
        out.append(
            "ctrl motion=%r gravity_scale=%r stick=%r"
            % (
                getattr(ctrl, "MotionScale", None),
                getattr(ctrl, "GravityScale", None),
                getattr(ctrl, "EnableStickToGround", None),
            )
        )
    except Exception as ex:
        out.append("model err %r" % (ex,))
    try:
        out.append("cands=%r" % ([c[0] for c in _cand_list(av, ctrl, model)],))
    except Exception as ex:
        out.append("cands err %r" % (ex,))
    text = "\n".join(out) + "\n"
    _write_text("move_diag.txt", text)
    return text


def _set(name, on):
    if name not in _STATE:
        raise ValueError("unknown feature %r" % (name,))
    _STATE[name]["manual"] = bool(on)


def _auto(name):
    if name not in _STATE:
        raise ValueError("unknown feature %r" % (name,))
    _STATE[name]["manual"] = None


def mv(cmd):
    """One-line command parser for the GUI/Python channel."""
    try:
        parts = str(cmd or "").strip().lower().split()
        if not parts:
            return "mv: fly|speed|highjump|telekill|probe|status|diag|off"
        verb = parts[0]
        if verb in ("status", "st"):
            av = _local_avatar()
            return _status_text(av, _ctrl_for(av), _cfg())
        if verb == "diag":
            return diag()
        if verb == "probe":
            global _PROBE
            _PROBE = {"stage": 0, "ts": time.time()}
            av = _local_avatar()
            ctrl = _ctrl_for(av) if av is not None else None
            return "mv: probe armed cands=%r ctrl=%s" % (
                [c[0] for c in _cand_list(av, ctrl)],
                _CTRL_PATH or "-",
            )
        if verb == "off":
            for name in _BITS:
                _set(name, False)
            for name in _BITS:
                if _STATE[name]["applied"]:
                    av = _local_avatar()
                    _apply(name, av, _ctrl_for(av) if av else None,
                           _model_of(av) if av else None, False)
            return "mv: all off"
        if verb == "auto":
            for name in _BITS:
                _auto(name)
            return "mv: manual cleared, OPT bits drive"
        if verb == "speed":
            if len(parts) > 1:
                try:
                    v = float(parts[1])
                except Exception:
                    return "mv: speed <mult>"
                _TUNE["speed_mult"] = max(0.2, min(8.0, v))
                st = _STATE["speed"]
                # Restore the previous scale before the tick applies the new
                # one, otherwise the captured original is a scaled value.
                st["restore_first"] = bool(st["applied"])
                st["applied"] = False
                return "mv: speed_mult=%.2f" % (_TUNE["speed_mult"],)
            return "mv: speed_mult=%.2f on=%r" % (
                _TUNE["speed_mult"], _STATE["speed"]["applied"])
        if verb == "tune":
            if len(parts) < 3:
                return "mv: tune <key> <value>  keys=%s" % ",".join(sorted(_TUNE))
            k = parts[1]
            if k not in _TUNE:
                return "mv: unknown tune %r" % (k,)
            try:
                _TUNE[k] = float(parts[2])
            except Exception:
                return "mv: bad value %r" % (parts[2],)
            return "mv: %s=%.3f" % (k, _TUNE[k])
        if verb in _BITS:
            if len(parts) > 1:
                val = parts[1]
                if val in ("on", "1", "true"):
                    _set(verb, True)
                elif val in ("off", "0", "false"):
                    _set(verb, False)
                elif val == "toggle":
                    _set(verb, not bool(_STATE[verb]["manual"]))
                elif val == "auto":
                    _auto(verb)
                else:
                    return "mv: %s on|off|toggle|auto" % (verb,)
            else:
                _set(verb, not bool(_STATE[verb]["manual"]))
            return "mv: %s manual=%r applied=%r" % (
                verb, _STATE[verb]["manual"], _STATE[verb]["applied"])
        return "mv: unknown %r" % (verb,)
    except Exception:
        _log("mv: %s" % traceback.format_exc())
        return "mv: error (see move_err.txt)"
