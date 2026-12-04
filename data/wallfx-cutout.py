#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The outline maps are based on wallfx (home/.local/bin/wallfx) from
# diegoMalagrida/pocket-dots, GPL-3.0: https://github.com/diegoMalagrida/pocket-dots
"""wallfx-cutout — the maps behind Lumen's "outline" wallpaper transition.

The transition draws the outline of a wallpaper's subject first, fills the
subject in, and lets the rest of the picture spread out of it. For that the
shader needs to know, for every pixel of the NEW wallpaper, how far it is from
the subject's silhouette, where along the outline it lies, and in what order
the outside arrives. This script cuts the subject out (BiRefNet, through
rembg) and writes those numbers as two small pictures:

    <cache>/<key>-field.png   G: depth inside the subject (0 on its outline)
                              B: signed distance near the outline
    <cache>/<key>-line.png    R: position along the outline (two pens from the top)
                              G,B: the order in which the outside arrives, 16 bits
    <cache>/<key>.json        whether the picture has a clear subject at all

<key> is the first 16 hex digits of sha1("<real path>|<size>|<mtime>"), the
same key Lumen computes. A wallpaper without a clear subject gets only the
.json, and Lumen gives it the other transition (pixel colonies).

    wallfx-cutout.py setup            create the environment and fetch the model (about 1 GB)
    wallfx-cutout.py map IMAGE        maps of one picture; prints "outline" or "contagion"
    wallfx-cutout.py warm FOLDER      maps of every picture in a folder that has none yet
    wallfx-cutout.py status           whether the environment is ready

The environment lives in $XDG_DATA_HOME/lumen/wallfx (venv, models) and the
maps in $XDG_CACHE_HOME/lumen/wallfx. Everything runs on the CPU: the maps are
made once per wallpaper, in the background.
"""
import hashlib
import json
import os
import subprocess
import sys

HOME = os.path.expanduser("~")
DATA = os.path.join(os.environ.get("XDG_DATA_HOME") or os.path.join(HOME, ".local", "share"), "lumen", "wallfx")
CACHE = os.path.join(os.environ.get("XDG_CACHE_HOME") or os.path.join(HOME, ".cache"), "lumen", "wallfx")
VENV = os.path.join(DATA, "venv")
VENV_PY = os.path.join(VENV, "bin", "python")
MODELS = os.path.join(DATA, "models")
MODEL = "birefnet-general-lite"
# A second opinion where the light model sees no subject at all (a painted
# dragon in the sky, say): slower, so asked only then.
MODEL_FULL = "birefnet-general"
PACKAGES = ["rembg", "onnxruntime", "opencv-python-headless", "numpy", "pillow"]
EXTENSIONS = (".jpg", ".jpeg", ".png", ".webp", ".avif", ".bmp")

FIELD_MAX = 1280    # long side of a map; the shader interpolates it
SD_RANGE = 16.0     # the signed distance is stored within +-16 map pixels of the outline
VERSION = 2         # of the maps; raise it to have them all redrawn


def key(image):
    st = os.stat(image)
    return hashlib.sha1(f"{os.path.realpath(image)}|{st.st_size}|{int(st.st_mtime)}".encode()).hexdigest()[:16]


def in_venv():
    # Not by the interpreter's real path: the environment's python is a link to the system's.
    return os.path.realpath(sys.prefix) == os.path.realpath(VENV)


def reexec_in_venv():
    """The cut-out's libraries live in their own environment: hand over to it."""
    if in_venv():
        return
    if not os.path.exists(VENV_PY):
        print("wallfx-cutout: not set up; run: wallfx-cutout.py setup", file=sys.stderr)
        sys.exit(3)
    os.execv(VENV_PY, [VENV_PY, os.path.abspath(__file__), *sys.argv[1:]])


# ───────────────────────────── the cut-out ─────────────────────────────

_session = None
_session_full = None


def session():
    global _session
    if _session is None:
        os.environ["U2NET_HOME"] = MODELS
        from rembg import new_session
        _session = new_session(MODEL, providers=["CPUExecutionProvider"])
    return _session


def cutout(im):
    """The subject's mask, as a greyscale picture of im's size."""
    from rembg import remove
    return remove(im, session=session(), only_mask=True)


def cutout_full(im):
    """The same with the full-size model."""
    global _session_full
    from rembg import new_session, remove
    if _session_full is None:
        _session_full = new_session(MODEL_FULL, providers=["CPUExecutionProvider"])
    return remove(im, session=_session_full, only_mask=True)


def value_noise(rng, w, h, scale):
    import numpy as np
    nx, ny = int(w / scale) + 3, int(h / scale) + 3
    lat = rng.random((ny, nx))
    xs = np.arange(w) / scale
    ys = np.arange(h) / scale
    ix, iy = xs.astype(int), ys.astype(int)
    fx, fy = xs - ix, ys - iy
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    top = lat[iy][:, ix] * (1 - fx) + lat[iy][:, ix + 1] * fx
    bot = lat[iy + 1][:, ix] * (1 - fx) + lat[iy + 1][:, ix + 1] * fx
    return top * (1 - fy)[:, None] + bot * fy[:, None]


def save(path, array):
    """Written under another name first: Lumen may be reading the old one."""
    from PIL import Image
    tmp = f"{path}.{os.getpid()}.tmp.png"
    Image.fromarray(array, "RGB" if array.ndim == 3 else "L").save(tmp)
    os.replace(tmp, path)


def make_maps(image, force=False):
    """True when IMAGE has a clear subject and its maps are written."""
    import cv2
    import numpy as np
    from PIL import Image

    os.makedirs(CACHE, exist_ok=True)
    base = os.path.join(CACHE, key(image))
    meta_path = base + ".json"
    if not force and os.path.exists(meta_path):
        try:
            meta = json.load(open(meta_path))
            if meta.get("version") == VERSION:
                if not meta.get("ok"):
                    return False
                if os.path.exists(base + "-field.png") and os.path.exists(base + "-line.png"):
                    return True
        except (OSError, ValueError):
            pass

    Image.MAX_IMAGE_PIXELS = None           # the folder is the user's own; 10 000 px upscales are expected
    im = Image.open(image)
    im.draft("RGB", (FIELD_MAX, FIELD_MAX))  # a JPEG is decoded straight to a smaller size
    im = im.convert("RGB")
    im.thumbnail((FIELD_MAX, FIELD_MAX))
    # The cut-out is the slow part and does not depend on how the maps are
    # drawn, so it is kept: redrawing the maps does not redo it.
    mask_path = base + "-mask.png"
    if os.path.exists(mask_path):
        mask = Image.open(mask_path).convert("L")
    else:
        mask = cutout(im).convert("L")
        save(mask_path, np.asarray(mask))
    def measure(mask):
        m = np.asarray(mask.resize(im.size), np.float32) / 255.0
        h, w = m.shape
        b = (m > 0.5).astype(np.uint8)
        # Specks of foreground go: they would be drawn as dots all over the screen.
        n, lab, stats, _ = cv2.connectedComponentsWithStats(b, connectivity=8)
        keep = np.zeros(n, bool)
        keep[1:] = stats[1:, cv2.CC_STAT_AREA] >= 0.002 * w * h
        b = keep[lab].astype(np.uint8)
        return m, b, h, w, float(b.mean()), float(((m > 0.1) & (m < 0.9)).mean())

    m, b, h, w, cover, unsure = measure(mask)
    if cover < 0.008:
        full_path = base + "-mask-full.png"
        if os.path.exists(full_path):
            full = Image.open(full_path).convert("L")
        else:
            full = cutout_full(im).convert("L")
            save(full_path, np.asarray(full))
        m, b, h, w, cover, unsure = measure(full)
    # A subject takes part of the picture: not nearly all of it (the model
    # calls a whole poster "foreground"), not a crumb, and the model has to
    # be sure about it.
    ok = 0.008 <= cover <= 0.8 and unsure <= 0.06
    meta = {"version": VERSION, "image": image, "ok": ok, "cover": round(cover, 3), "unsure": round(unsure, 3),
            "width": w, "height": h}
    if not ok:
        json.dump(meta, open(meta_path, "w"))
        return False

    din = cv2.distanceTransform(b, cv2.DIST_L2, 5)
    dout = cv2.distanceTransform(1 - b, cv2.DIST_L2, 5)
    sd = dout - din                                   # > 0 outside the subject

    # Inwards: 0 on the silhouette, 1 at its deepest point.
    inner = np.clip(din / max(np.percentile(din[b > 0], 99), 1.0), 0, 1)

    # Outwards: the distance to the subject, roughened with noise so that the
    # front is not a perfect offset of the silhouette, then ranked, so that
    # the covered AREA grows evenly with time.
    rng = np.random.default_rng(int(key(image)[:8], 16))
    noise = 0.6 * value_noise(rng, w, h, w / 9.0) + 0.4 * value_noise(rng, w, h, w / 28.0)
    warped = dout * (0.75 + 0.5 * noise) + noise * 0.08 * max(w, h)
    outside = b == 0
    order = np.zeros((h, w), np.float32)
    vals = warped[outside]
    rank = np.empty(vals.size)
    rank[np.argsort(vals, kind="stable")] = np.arange(vals.size)
    order[outside] = rank / max(vals.size - 1, 1)

    # Along the outline: every contour is drawn from its top point by two
    # pens going round in opposite directions, which meet at the far side.
    edge = np.zeros((h, w), np.uint8)
    param_at = np.zeros((h, w), np.float32)
    contours, _ = cv2.findContours(b, cv2.RETR_LIST, cv2.CHAIN_APPROX_NONE)
    for c in contours:
        # Tiny contours (the holes between flames, the gaps in a cloud) would
        # be a spray of dots before anything else: they get no line.
        if len(c) < 40 or abs(cv2.contourArea(c)) < 0.0008 * w * h:
            continue
        c = c[:, 0, :]
        seg = np.sqrt((np.diff(c, axis=0, append=c[:1]) ** 2).sum(1))
        s = np.concatenate([[0], np.cumsum(seg)[:-1]])
        length = s[-1] + seg[-1]
        s = (s - s[np.argmin(c[:, 1])]) % length
        p = np.minimum(s, length - s) / (length / 2)
        # Where the subject runs off the picture its contour follows the
        # border, and that is not an outline: no line there.
        p[(c[:, 0] <= 1) | (c[:, 0] >= w - 2) | (c[:, 1] <= 1) | (c[:, 1] >= h - 2)] = -1
        edge[c[:, 1], c[:, 0]] = 1
        param_at[c[:, 1], c[:, 0]] = p
    line = np.zeros((h, w), np.uint8)
    if edge.any():
        # Each pixel near the outline takes the position of the nearest
        # contour pixel (labels count the contour pixels in raster order).
        _, labels = cv2.distanceTransformWithLabels(1 - edge, cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
        ys, xs = np.nonzero(edge)
        table = np.concatenate([[0], param_at[ys, xs]])
        near = np.abs(sd) < SD_RANGE
        v = table[labels[near]]
        line[near] = np.where(v < 0, 0, np.clip(v * 255, 1, 255)).astype(np.uint8)

    # No alpha channel anywhere: these are numbers, and a renderer would
    # premultiply them.
    field = np.zeros((h, w, 3), np.uint8)
    field[..., 1] = np.clip(inner * 255, 0, 255)
    field[..., 2] = np.clip((sd + SD_RANGE) / (2 * SD_RANGE) * 255, 0, 255)
    smooth = cv2.GaussianBlur(order, (0, 0), 4.0)
    q = np.clip(smooth * 65535.0 + 0.5, 0, 65535).astype(np.uint16)
    lines = np.zeros((h, w, 3), np.uint8)
    lines[..., 0] = line
    lines[..., 1] = q >> 8
    lines[..., 2] = q & 255
    save(base + "-field.png", field)
    save(base + "-line.png", lines)
    json.dump(meta, open(meta_path, "w"))
    return True


def listing(folder):
    out = []
    for name in sorted(os.listdir(folder)):
        path = os.path.join(folder, name)
        if name.lower().endswith(EXTENSIONS) and os.path.isfile(path):
            out.append(path)
    return out


def warm(folder):
    """Every picture of FOLDER that has no maps yet, one at a time. Safe to
    stop at any point: what is done stays done."""
    import fcntl
    import time
    os.makedirs(CACHE, exist_ok=True)
    lock = open(os.path.join(CACHE, ".warm.lock"), "w")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        return 0                               # another one is already on it
    failed = 0
    for path in listing(folder):
        started = time.monotonic()
        try:
            cached = os.path.exists(os.path.join(CACHE, key(path) + ".json"))
            kind = "outline" if make_maps(path) else "contagion"
            took = "" if cached else f"  ({time.monotonic() - started:.1f} s)"
            print(f"{kind:9}  {os.path.basename(path)}{took}", flush=True)
        except Exception as e:                 # one bad file must not stop the rest
            failed += 1
            print(f"error      {os.path.basename(path)}: {e}", file=sys.stderr, flush=True)
    return 1 if failed else 0


def ready():
    """The environment exists and the model is in (rembg chooses where under MODELS)."""
    if not os.path.exists(VENV_PY):
        return False
    return any(name == MODEL + ".onnx" for _, _, names in os.walk(MODELS) for name in names)


def setup():
    """The environment and the model. Uses uv when it is installed (quicker),
    Python's own venv and pip otherwise."""
    import shutil
    os.makedirs(MODELS, exist_ok=True)
    uv = shutil.which("uv")
    if not os.path.exists(VENV_PY):
        print(f"Creating the environment in {VENV} …", flush=True)
        if uv:
            subprocess.run([uv, "venv", "-q", VENV], check=True)
        else:
            subprocess.run([sys.executable, "-m", "venv", VENV], check=True)
    print("Installing " + ", ".join(PACKAGES) + " (about 800 MB) …", flush=True)
    if uv:
        subprocess.run([uv, "pip", "install", "--python", VENV_PY, *PACKAGES], check=True)
    else:
        subprocess.run([VENV_PY, "-m", "pip", "install", "--disable-pip-version-check", "--progress-bar", "off", *PACKAGES],
                       check=True)
    print(f"Fetching the {MODEL} model (about 220 MB; the larger {MODEL_FULL}, about 970 MB, comes later if a wallpaper needs it) …", flush=True)
    subprocess.run([VENV_PY, os.path.abspath(__file__), "fetch-model"], check=True)
    print("Ready. Lumen now prepares the outlines of your wallpapers in the background.", flush=True)
    return 0


def main(argv):
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return 0
    command, rest = argv[0], argv[1:]
    if command == "setup":
        return setup()
    if command == "status":
        print("ready" if ready() else "not set up")
        return 0 if ready() else 3
    if command == "key" and rest:
        print(key(rest[0]))
        return 0
    if command == "fetch-model":
        reexec_in_venv()
        session()
        return 0
    if command == "map" and rest:
        reexec_in_venv()
        print("outline" if make_maps(rest[0], force="--force" in rest) else "contagion")
        return 0
    if command == "warm" and rest:
        reexec_in_venv()
        return warm(rest[0])
    print(f"wallfx-cutout: unknown command '{command}'", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
