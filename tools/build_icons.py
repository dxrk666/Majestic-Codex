#!/usr/bin/env python3
"""
Build Majestic Codex icon assets from resources/logo_source.(png|jpg):
  - Flood-fills and removes the external checkerboard background around the shield
    strictly up to the dark outer contour (interior white/crimson elements untouched).
  - Removes white anti-aliasing / JPEG fringe along the outer edge and applies clean
    1px alpha smoothing on the high-resolution alpha mask.
  - Centers the shield on a transparent square canvas with ~6% margin.
  - Generates:
      * resources/logo_128.png  (RGBA 128x128, Lanczos) — embedded via RCDATA for UI header
      * resources/app.ico       (multi-size 16, 24, 32, 48, 64, 128, 256 px) — exe & tray

Usage:
    python tools/build_icons.py
"""

from __future__ import annotations

import argparse
from collections import deque
import io
from pathlib import Path
import struct

from PIL import Image, ImageFilter


REPO_ROOT = Path(__file__).resolve().parent.parent
RESOURCES_DIR = REPO_ROOT / "resources"
ICO_SIZES = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]


def find_source_logo(resources_dir: Path) -> Path:
    for ext in (".png", ".jpg", ".jpeg", ".webp"):
        candidate = resources_dir / f"logo_source{ext}"
        if candidate.is_file():
            return candidate
    raise FileNotFoundError(
        f"Source logo not found in {resources_dir} (expected logo_source.png or logo_source.jpg)."
    )


def _luma(r: int, g: int, b: int) -> float:
    return 0.299 * r + 0.587 * g + 0.114 * b


def _is_neutral_light(r: int, g: int, b: int, luma_min: float) -> bool:
    """True for neutral gray/white checkerboard & bright JPEG edge pixels."""
    sat = max(r, g, b) - min(r, g, b)
    return sat <= 36 and _luma(r, g, b) >= luma_min


def remove_outer_background(img: Image.Image) -> Image.Image:
    """
    Flood-fill from all 4 outer edges across light/gray checkerboard pixels up to the
    dark outer shield contour, then defringe + apply 1px edge smoothing.
    Interior white/crimson pixels remain completely untouched.
    """
    rgba = img.convert("RGBA")
    w, h = rgba.size
    px = rgba.load()

    # Pass 1: BFS flood-fill from image borders across neutral background pixels
    # Outer shield contour is very dark (~luma 22..38), checkerboard is ~luma 215..255.
    bg = bytearray(w * h)
    q: deque[tuple[int, int]] = deque()

    def try_seed(x: int, y: int) -> None:
        idx = y * w + x
        if bg[idx]:
            return
        r, g, b, a = px[x, y]
        if a < 16 or _is_neutral_light(r, g, b, luma_min=110.0):
            bg[idx] = 1
            q.append((x, y))

    for x in range(w):
        try_seed(x, 0)
        try_seed(x, h - 1)
    for y in range(h):
        try_seed(0, y)
        try_seed(w - 1, y)

    while q:
        x, y = q.popleft()
        for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
            if 0 <= nx < w and 0 <= ny < h:
                idx = ny * w + nx
                if not bg[idx]:
                    r, g, b, a = px[nx, ny]
                    if a < 16 or _is_neutral_light(r, g, b, luma_min=105.0):
                        bg[idx] = 1
                        q.append((nx, ny))

    # Pass 2: Strip any remaining 1-2px light/mid-gray JPEG halo touching the background
    # without eroding into the solid dark contour (~luma 22..42).
    for luma_cut in (80.0, 62.0):
        to_mark: list[int] = []
        for y in range(h):
            row = y * w
            for x in range(w):
                idx = row + x
                if bg[idx]:
                    continue
                # Check 8-neighborhood for background contact
                touches_bg = False
                for dy in (-1, 0, 1):
                    ny = y + dy
                    if ny < 0 or ny >= h:
                        touches_bg = True
                        break
                    nrow = ny * w
                    for dx in (-1, 0, 1):
                        nx = x + dx
                        if nx < 0 or nx >= w or bg[nrow + nx]:
                            touches_bg = True
                            break
                    if touches_bg:
                        break
                if touches_bg:
                    r, g, b, _ = px[x, y]
                    if _is_neutral_light(r, g, b, luma_min=luma_cut):
                        to_mark.append(idx)
        for idx in to_mark:
            bg[idx] = 1

    # Pass 3: Defringe outer 2px ring of foreground pixels toward the dark shield contour
    # so zero bright-gray pixels bleed during downscaling or alpha feathering.
    contour_rgb = (22, 27, 35)
    ring1 = bytearray(w * h)
    for y in range(h):
        row = y * w
        for x in range(w):
            idx = row + x
            if bg[idx]:
                continue
            for dy in (-1, 0, 1):
                ny = y + dy
                if 0 <= ny < h:
                    nrow = ny * w
                    for dx in (-1, 0, 1):
                        nx = x + dx
                        if 0 <= nx < w and bg[nrow + nx]:
                            ring1[idx] = 1
                            break
                if ring1[idx]:
                    break

    # Build raw alpha mask and defringe boundary pixels
    alpha_mask = Image.new("L", (w, h), 0)
    apx = alpha_mask.load()
    for y in range(h):
        row = y * w
        for x in range(w):
            idx = row + x
            if bg[idx]:
                px[x, y] = (contour_rgb[0], contour_rgb[1], contour_rgb[2], 0)
                apx[x, y] = 0
            else:
                r, g, b, _ = px[x, y]
                if ring1[idx] and _luma(r, g, b) > 42.0:
                    px[x, y] = (contour_rgb[0], contour_rgb[1], contour_rgb[2], 255)
                else:
                    px[x, y] = (r, g, b, 255)
                apx[x, y] = 255

    # Pass 4: Gentle 1px anti-aliasing along the outer alpha silhouette only.
    # Blur alpha slightly and keep full opacity strictly inside the shield.
    smoothed_alpha = alpha_mask.filter(ImageFilter.GaussianBlur(radius=0.85))
    spx = smoothed_alpha.load()
    for y in range(h):
        row = y * w
        for x in range(w):
            idx = row + x
            if not bg[idx] and not ring1[idx]:
                # Deep interior of shield: 100% opaque
                r, g, b, _ = px[x, y]
                px[x, y] = (r, g, b, 255)
            else:
                # Edge feathering: color is already dark contour_rgb, no white fringe possible
                a = spx[x, y]
                if a < 12:
                    px[x, y] = (0, 0, 0, 0)
                else:
                    r, g, b, _ = px[x, y]
                    px[x, y] = (r, g, b, a)

    return rgba


def center_on_square_canvas(cutout: Image.Image, margin_ratio: float = 0.06) -> Image.Image:
    """Crop tightly to non-transparent pixels and center on a transparent square canvas."""
    alpha = cutout.getchannel("A")
    # Use alpha >= 16 threshold for tight visual bounding box
    mask_tight = alpha.point(lambda v: 255 if v >= 16 else 0)
    bbox = mask_tight.getbbox()
    if bbox is None:
        raise RuntimeError("Flood-fill removed the entire image; check source logo contrast.")

    cropped = cutout.crop(bbox)
    cw, ch = cropped.size
    content_side = max(cw, ch)
    canvas_side = int(round(content_side / (1.0 - 2.0 * margin_ratio)))
    canvas_side = max(canvas_side, content_side + 4)

    canvas = Image.new("RGBA", (canvas_side, canvas_side), (0, 0, 0, 0))
    ox = (canvas_side - cw) // 2
    oy = (canvas_side - ch) // 2
    canvas.paste(cropped, (ox, oy), cropped)
    return canvas


def _encode_ico_dib_frame(rgba: Image.Image) -> bytes:
    """Encode an RGBA image as a standard 32-bit BGRA DIB + 1-bpp AND mask for Windows ICO."""
    w, h = rgba.size
    px = rgba.convert("RGBA").tobytes()

    # Bottom-up BGRA XOR bitmap
    xor_rows = bytearray()
    for y in range(h - 1, -1, -1):
        row_off = y * w * 4
        for x in range(w):
            o = row_off + x * 4
            r, g, b, a = px[o], px[o + 1], px[o + 2], px[o + 3]
            xor_rows.extend((b, g, r, a))

    # Bottom-up 1-bpp AND mask padded to 4-byte boundary per scanline
    and_stride = ((w + 31) // 32) * 4
    and_mask = bytearray(and_stride * h)
    for y in range(h - 1, -1, -1):
        dst_row = (h - 1 - y) * and_stride
        row_off = y * w * 4
        for x in range(w):
            a = px[row_off + x * 4 + 3]
            if a == 0:
                and_mask[dst_row + (x >> 3)] |= 0x80 >> (x & 7)

    # BITMAPINFOHEADER (biHeight = 2 * h per ICO spec: XOR + AND masks)
    bih = struct.pack(
        "<IiiHHIIiiII",
        40,              # biSize
        w,               # biWidth
        h * 2,           # biHeight (XOR + AND)
        1,               # biPlanes
        32,              # biBitCount
        0,               # biCompression (BI_RGB)
        len(xor_rows) + len(and_mask),  # biSizeImage
        0, 0, 0, 0,
    )
    return bih + bytes(xor_rows) + bytes(and_mask)


def _save_windows_ico(master: Image.Image, ico_path: Path) -> None:
    """
    Write canonical Windows ICO:
      - 16, 24, 32, 48, 64, 128 px as 32-bit BGRA DIB (maximum Win32/Explorer compatibility)
      - 256 px as PNG (standard Vista+ high-DPI format)
    """
    frames: list[tuple[int, int, bytes]] = []
    for w, h in ICO_SIZES:
        resized = master.resize((w, h), Image.Resampling.LANCZOS)
        if w >= 256:
            buf = io.BytesIO()
            resized.save(buf, format="PNG", optimize=True)
            data = buf.getvalue()
        else:
            data = _encode_ico_dib_frame(resized)
        frames.append((w, h, data))

    count = len(frames)
    header = struct.pack("<HHH", 0, 1, count)
    dir_entries = bytearray()
    payload = bytearray()
    offset = 6 + count * 16

    for w, h, data in frames:
        dir_entries.extend(
            struct.pack(
                "<BBBBHHII",
                0 if w >= 256 else w,
                0 if h >= 256 else h,
                0,   # bColorCount
                0,   # bReserved
                1,   # wPlanes
                32,  # wBitCount
                len(data),
                offset,
            )
        )
        payload.extend(data)
        offset += len(data)

    ico_path.write_bytes(header + bytes(dir_entries) + bytes(payload))


def build_icons(source_path: Path, output_dir: Path, margin_ratio: float = 0.06) -> tuple[Path, Path]:
    src = Image.open(source_path)
    cutout = remove_outer_background(src)
    master = center_on_square_canvas(cutout, margin_ratio=margin_ratio)

    logo_128_path = output_dir / "logo_128.png"
    logo_128 = master.resize((128, 128), Image.Resampling.LANCZOS)
    logo_128.save(logo_128_path, format="PNG", optimize=True)

    ico_path = output_dir / "app.ico"
    _save_windows_ico(master, ico_path)

    return logo_128_path, ico_path


def main() -> int:
    parser = argparse.ArgumentParser(description="Build Majestic Codex PNG + ICO icon assets.")
    parser.add_argument("--source", type=Path, default=None, help="Optional path to source logo image.")
    parser.add_argument("--output-dir", type=Path, default=RESOURCES_DIR, help="Output directory (default: resources/).")
    parser.add_argument("--margin", type=float, default=0.06, help="Transparent canvas margin ratio (default: 0.06).")
    args = parser.parse_args()

    source_path = args.source if args.source is not None else find_source_logo(args.output_dir)
    logo_128_path, ico_path = build_icons(source_path, args.output_dir, margin_ratio=args.margin)

    with Image.open(logo_128_path) as png_check:
        print(f"[OK] {logo_128_path} ({png_check.size[0]}x{png_check.size[1]}, {png_check.mode}, {logo_128_path.stat().st_size} bytes)")
    with Image.open(ico_path) as ico_check:
        sizes = sorted(ico_check.info.get("sizes", []))
        print(f"[OK] {ico_path} (sizes={sizes}, {ico_path.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
