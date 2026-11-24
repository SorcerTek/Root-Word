#!/usr/bin/env python3
"""
Root Word - boot screen builder.

Converts Marvin's boot animation (GIF) and logo (JPEG) into the small JPEG
files the firmware plays at startup, sized for the screen width.

    pip install pillow
    python make_boot_assets.py "Boot Logo and animation" --out . --width 720

Writes rootword/boot/:
    frame-00.jpg ... frame-NN.jpg   animation frames
    logo.jpg                        final logo
    boot.txt                        frame count, frame time (ms), heights, background colour
"""
import argparse
from pathlib import Path

from PIL import Image, ImageSequence


def corner_colour(im: Image.Image):
    """Average colour of the four corners, used to fill the rest of the screen."""
    im = im.convert("RGB")
    w, h = im.size
    pts = [(2, 2), (w - 3, 2), (2, h - 3), (w - 3, h - 3)]
    cols = [im.getpixel(p) for p in pts]
    return tuple(sum(c[i] for c in cols) // len(cols) for i in range(3))


def fit_width(im: Image.Image, width: int) -> Image.Image:
    h = round(im.height * width / im.width)
    return im.convert("RGB").resize((width, h), Image.LANCZOS)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src", help="folder with the .gif animation and the logo .jpeg")
    ap.add_argument("--out", default=".")
    ap.add_argument("--width", type=int, default=720)
    ap.add_argument("--quality", type=int, default=85)
    ap.add_argument("--tween", type=int, default=1,
                    help="blended in-between frames to add between each pair (smoother playback)")
    args = ap.parse_args()

    src = Path(args.src)
    gif = next(p for p in src.iterdir() if p.suffix.lower() == ".gif")
    logo = next(p for p in src.iterdir() if "logo" in p.name.lower() and p.suffix.lower() in (".jpg", ".jpeg", ".png"))
    out = Path(args.out) / "rootword" / "boot"
    out.mkdir(parents=True, exist_ok=True)

    for old in out.glob("frame-*.jpg"):
        old.unlink()
    anim = Image.open(gif)
    durations = []
    frames = []
    for frame in ImageSequence.Iterator(anim):
        durations.append(frame.info.get("duration", 100) or 100)
        frames.append(fit_width(frame, args.width))
    # Cross-fade extra frames between each pair so the motion looks smoother.
    steps = args.tween + 1
    smooth = []
    for i, f in enumerate(frames):
        smooth.append(f)
        if i + 1 < len(frames):
            for t in range(1, steps):
                smooth.append(Image.blend(f, frames[i + 1], t / steps))
    for n, f in enumerate(smooth):
        f.save(out / f"frame-{n:02d}.jpg", quality=args.quality, optimize=True)
    count = len(smooth)
    frame_h = round(anim.height * args.width / anim.width)

    logo_im = Image.open(logo)
    bg = corner_colour(logo_im)
    logo_fit = fit_width(logo_im, args.width)
    logo_fit.save(out / "logo.jpg", quality=90, optimize=True)

    ms = round(sum(durations) / len(durations) / steps)
    (out / "boot.txt").write_text(
        f"frames={count}\nframe_ms={ms}\nframe_h={frame_h}\nlogo_h={logo_fit.height}\n"
        f"bg={bg[0]:02x}{bg[1]:02x}{bg[2]:02x}\n", encoding="utf-8")
    total = sum(p.stat().st_size for p in out.iterdir())
    print(f"{count} frames at {ms} ms, background #{bg[0]:02x}{bg[1]:02x}{bg[2]:02x}, {total / 1e6:.1f} MB in {out}")


if __name__ == "__main__":
    main()
