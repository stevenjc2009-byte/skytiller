"""Atlas lists (.t3s), sprites.h / sprite_names.c, and preview sheets."""
from PIL import Image, ImageDraw, ImageFont
from .detail import PPM
from . import p_feed as FD, p_ion as I, p_cmd as C, p_tank as T, p_eng as E, p_couple as K, p_util as U, p_new as N, p_dock as DK, fx, ui
from . import p_plane as PL, p_cmd2 as C2, p_eng2 as E2, p_util2 as U2, p_size as SZ, p_wheel as WH, p_rover2 as R2

# Catalogue sprites first (PartDef.sprite), then the extras the renderer looks up by name.
PART_GROUPS = [
    ('Command', [('pod1', C.pod1), ('pod3', C.pod3), ('probe', C.probe)]),
    ('Fuel tanks', [(f'tank_{k}', (lambda k=k, w=w, h=h: T.tank(k, w, h))) for k, w, h in T.TANKS]),
    ('Engines', [('eng_wren', E.eng_wren), ('eng_kestrel', E.eng_kestrel), ('eng_heron', E.eng_heron),
                 ('eng_lumen', E.eng_lumen), ('eng_goliath', E.eng_goliath)]),
    ('Coupling', [('decoupler_1', lambda: K.decoupler(1.2, 0.25)), ('decoupler_2', lambda: K.decoupler(2, 0.3)),
                  ('decoupler_3', lambda: K.decoupler(3, 0.4)), ('sidesep', K.sidesep),
                  ('adapter_21', lambda: K.adapter(1.2, 2, 0.8)), ('adapter_32', lambda: K.adapter(2, 3, 1.0))]),
    ('Aero', [('nose_1', lambda: K.nose(1.2, 1.2, True)), ('nose_2', lambda: K.nose(2, 2)),
              ('nose_3', lambda: K.nose(3, 2.8)), ('fin', U.fin),
              ('fairing_2', lambda: K.fairing_base(2, 0.4)), ('fairing_3', lambda: K.fairing_base(3, 0.5))]),
    ('Utility', [('chute', U2.chute), ('chute_radial', U2.chute_radial),
                 ('heatshield_2', lambda: U.heatshield(2, 0.4)), ('heatshield_3', lambda: U.heatshield(3, 0.5)),
                 ('legs', U.legs), ('astronaut', U.astronaut)]),
    ('Extras', [('fshell2_body', lambda: K.fshell(1.1, 1, False)), ('fshell2_cap', lambda: K.fshell(1.1, 2.2, True)),
                ('fshell3_body', lambda: K.fshell(1.6, 1, False)), ('fshell3_cap', lambda: K.fshell(1.6, 3.2, True)),
                ('flag', U.flag)]),
    # 2026-12-01 content batch (tools/art/p_new.py -> p_power, p_res, p_misc), appended so older indices stay put.
    ('New parts', N.GROUP),
    ('New extras', N.EXTRAS),
    # 2026-12-02 engine shroud skirts (one per decoupler width), drawn stretched to the engine's height.
    ('Shrouds', [('shroud_1', lambda: K.shroud(1.2)), ('shroud_2', lambda: K.shroud(2.0)),
                 ('shroud_3', lambda: K.shroud(3.0))]),
    # 2026-12-02 SFS-style fairings: catalogue picture of the shell half part (P_FAIRING_SHELL).
    ('Fairing halves', [('fairing_half', lambda: K.fshell_part(1.0, 4.0))]),
    # 2026-12-02 fuel line batch (tools/art/p_feed.py).
    ('Fuel line', [('fuel_line', FD.fuel_line)]),
    # 2026-12-02 FEAT-4 ion engine + gas flask (tools/art/p_ion.py), appended last.
    ('Ion parts', I.GROUP),
    # ---- FEAT-1 planes (2026-12-02): wings, elevator, air-breathing jets (tools/art/p_plane.py) ----
    ('Planes', PL.GROUP),
    # 2026-12-02 docking ports (GAME-3, tools/art/p_dock.py): docking face at the image top.
    ('Docking', DK.GROUP),
    # 2026-12-02 sizes batch (17:47): more pods, probes, engines, chutes, antennas, sizes.
    ('Command 2', [('pod_thimble', C2.pod_thimble), ('pod_duet', C2.pod_duet), ('pod_citadel', C2.pod_citadel), ('probe_speck', C2.probe_speck), ('probe_beacon', C2.probe_beacon), ('probe_oracle', C2.probe_oracle)]),
    ('Engines 2', [('eng_finch', E2.eng_finch), ('eng_robin', E2.eng_robin), ('eng_plover', E2.eng_plover), ('eng_magpie', E2.eng_magpie), ('eng_albatross', E2.eng_albatross), ('eng_condor', E2.eng_condor), ('eng_limpet', E2.eng_limpet), ('eng_barnacle', E2.eng_barnacle)]),
    ('Utility 2', [('chute_big', U2.chute_big), ('drogue', U2.drogue), ('drogue_radial', U2.drogue_radial), ('ant_whip', U2.ant_whip),
                      ('ant_dish', U2.ant_dish), ('ant_tower', U2.ant_tower),
                      ('chute_big_open', lambda: U2.chute_big(True)), ('drogue_open', lambda: U2.drogue(True)),
                      ('drogue_radial_open', lambda: U2.drogue_radial(True)), ('ant_whip_mast', U2.ant_whip_mast),
                      ('ant_dish_arm', U2.ant_dish_arm), ('ant_dish_open', U2.ant_dish_open),
                      ('ant_tower_mast', U2.ant_tower_mast), ('ant_tower_open', U2.ant_tower_open)]),
    ('Sizes', SZ.GROUP),
    ('Legs 2', [('legs_truss', U.legs_truss), ('legs_shell', U.legs_shell), ('legs_xl', U.legs_xl)]),
    ('Wheels', WH.GROUP),
    # 2026-12-07 radiator + rover chassis / cab / light bar (tools/art/p_rover2.py), appended last.
    ('Radiator and rover bodies', R2.GROUP),
]


def parts_list():
    return [it for _, items in PART_GROUPS for it in items]


def fx_list():
    return [
        ('flame_core', fx.flame_core), ('flame_vac', fx.flame_vac),
        ('smoke', fx.smoke),
    ] + [(f'explosion_{i}', (lambda i=i: fx.explosion(i))) for i in range(6)] + [
        ('soft_circle', fx.soft_circle),
        ('star', fx.star), ('canopy_semi', fx.canopy_semi), ('canopy_full', fx.canopy_full),
        ('canopy_lines', fx.canopy_lines),
        ('gas_jet', fx.gas_jet), ('drogue_full', fx.drogue_full), ('drogue_semi', fx.drogue_semi),
    ]


UI_ORDER = [n for n, _ in ui.ICONS] + ['knob', 'panel']


FX_SHARP = ('canopy_semi', 'canopy_full', 'canopy_lines', 'drogue_full', 'drogue_semi')
SHARP_SHEETS = 3                 # partsh0..2: a 3DS texture is 1024 x 1024 at most
SHARP_FILL = 0.72 * 1024 * 1024  # share of a sheet handed to the packer


def write_sharp(root, phi, fhi):
    """Split the 2x part sprites (in index order) over up to SHARP_SHEETS atlases. Returns the first
    part index of each."""
    first, area = [0], 0
    for i, (n, im) in enumerate(phi):
        a = (im.width + 2) * (im.height + 2)
        if area + a > SHARP_FILL:
            first.append(i)
            area = 0
        area += a
    if len(first) > SHARP_SHEETS:
        raise ValueError('sharp part sprites need more sheets')
    for k in range(SHARP_SHEETS):
        a = first[k] if k < len(first) else len(phi)
        b = first[k + 1] if k + 1 < len(first) else len(phi)
        f = root / 'gfx' / f'partsh{k}.t3s'
        if a < b:
            write_t3s(root, f'partsh{k}', 'partsh', [n for n, _ in phi[a:b]])
        elif f.exists():
            f.unlink()
    write_t3s(root, 'fxh', 'fxh', [n for n, _ in fhi])
    return first


MASK_FMT = 'la8'   # paint masks: grey shade + alpha, 2 bytes a pixel (la4 bands the cylinder shading)
MASK_SHEETS = 3   # pmaskh0..2
MASK_FILL = 0.72 * 1024 * 1024


def write_masks(root, mlo, mhi):
    """Paint mask atlases (tools/art/pmask.py): pmask.t3s (normal) and pmaskh<k>.t3s (sharp), both in
    mask index order. mlo / mhi: lists of (name, Image). Returns the first mask index of each sharp sheet."""
    write_t3s(root, 'pmask', 'pmask', [n for n, _ in mlo], MASK_FMT)
    first, area = [0], 0
    for i, (n, im) in enumerate(mhi):
        a = (im.width + 2) * (im.height + 2)
        if area + a > MASK_FILL:
            first.append(i)
            area = 0
        area += a
    if len(first) > MASK_SHEETS:
        raise ValueError('sharp paint masks need more sheets')
    for k in range(MASK_SHEETS):
        a = first[k] if k < len(first) else len(mhi)
        b = first[k + 1] if k + 1 < len(first) else len(mhi)
        f = root / 'gfx' / f'pmaskh{k}.t3s'
        if a < b:
            write_t3s(root, f'pmaskh{k}', 'pmaskh', [n for n, _ in mhi[a:b]], MASK_FMT)
        elif f.exists():
            f.unlink()
    return first


def write_t3s(root, atlas, group, names, fmt='rgba8888'):
    lines = [f'--atlas -f {fmt} -z auto --border edge'] + [f'{group}/{n}.png' for n in names]
    (root / 'gfx' / f'{atlas}.t3s').write_text('\n'.join(lines) + '\n', newline='\n') if False else \
        (root / 'gfx' / f'{atlas}.t3s').open('w', newline='\n').write('\n'.join(lines) + '\n')


def FX_SHARP_ORDER(fxn):
    return {n: i for i, n in enumerate([n for n in fxn if n in FX_SHARP])}


def write_headers(root, parts, fxn, uin, split, masks=(), msplit=(0,)):
    L = ['// Generated by tools/gen_art.py - do not edit. Indices follow the .t3s order.',
         '#ifndef SKY_SPRITES_H', '#define SKY_SPRITES_H', '',
         '// Part sprites are drawn at PARTS_PX_PER_M pixels per metre: a part of w x h metres is a',
         '// round(w * PPM) x round(h * PPM) image. Image top = part local +y. fin, legs, sidesep and',
         '// chute_radial are drawn for the RIGHT side (mirror for the left); fshell* are LEFT halves.',
         '// Engine sprites carry no flame (FX sheet).',
         f'#define PARTS_PX_PER_M {PPM}.0f', '']
    for pre, names in (('PARTS', parts), ('FX', fxn), ('UI', uin)):
        L.append('enum {')
        for i, n in enumerate(names):
            L.append(f'    SPR_{pre}_{n.upper()} = {i},')
        L.append(f'    SPR_{pre}_COUNT = {len(names)}')
        L.append('};')
        L.append('')
    L += ['// Sharp (2x) sheets: partsh<k>.t3x holds parts g_spr_parts_hi[k] .. g_spr_parts_hi[k+1]-1;',
          '// g_spr_fx_hi[i] = index in fxh.t3x or -1.', f'#define SPR_PARTS_HI_SHEETS {len(split)}',
          'extern const short g_spr_parts_hi[SPR_PARTS_HI_SHEETS + 1];',
          'extern const signed char g_spr_fx_hi[SPR_FX_COUNT];', '',
          '// Paint masks (pmask.t3x normal, pmaskh<k>.t3x sharp): g_spr_mask[part sprite] = its mask index or -1;',
          '// pmaskh<k>.t3x holds masks g_spr_mask_hi[k] .. g_spr_mask_hi[k+1]-1.',
          f'#define SPR_MASK_COUNT {len(masks)}', f'#define SPR_MASK_HI_SHEETS {len(msplit)}',
          'extern const short g_spr_mask[SPR_PARTS_COUNT];',
          'extern const short g_spr_mask_hi[SPR_MASK_HI_SHEETS + 1];', '']
    L += ['extern const char *const g_spr_parts_names[SPR_PARTS_COUNT];',
          'int spr_parts_find(const char *name);', '', '#endif', '']
    d = root / 'source' / 'gfx'
    d.mkdir(parents=True, exist_ok=True)
    (d / 'sprites.h').open('w', newline='\n').write('\n'.join(L))
    C = ['// Generated by tools/gen_art.py - do not edit.', '#include <string.h>', '#include "sprites.h"', '',
         'const char *const g_spr_parts_names[SPR_PARTS_COUNT] = {']
    C += [f'    "{n}",' for n in parts]
    C += ['};', '', 'const short g_spr_parts_hi[SPR_PARTS_HI_SHEETS + 1] = { ' +
          ', '.join(str(v) for v in split + [len(parts)]) + ' };',
          'const signed char g_spr_fx_hi[SPR_FX_COUNT] = { ' +
          ', '.join(str(FX_SHARP_ORDER(fxn).get(n, -1)) for n in fxn) + ' };']
    mi = {n: i for i, n in enumerate(masks)}
    C += ['const short g_spr_mask[SPR_PARTS_COUNT] = {']
    vals = [str(mi.get(n, -1)) for n in parts]
    C += ['    ' + ', '.join(vals[k:k + 20]) + ',' for k in range(0, len(vals), 20)]
    C += ['};', 'const short g_spr_mask_hi[SPR_MASK_HI_SHEETS + 1] = { ' +
          ', '.join(str(v) for v in list(msplit) + [len(masks)]) + ' };']
    C += ['', 'int spr_parts_find(const char *name) {',
          '    for (int i = 0; i < SPR_PARTS_COUNT; i++)',
          '        if (strcmp(g_spr_parts_names[i], name) == 0) return i;',
          '    return -1;', '}', '']
    (d / 'sprite_names.c').open('w', newline='\n').write('\n'.join(C))


def write_profiles(root, parts):
    """source/sim/part_profile.c: each part sprite's drawn half-width per pixel row (half-pixel units,
    widest of the left / right side from the image centre). blueprint.c places radial parts against
    this real silhouette instead of a straight top-to-bottom taper. parts: list of (name, Image)."""
    H = ['// Generated by tools/gen_art.py - do not edit.', '#ifndef SKY_PART_PROFILE_H', '#define SKY_PART_PROFILE_H',
         '#include <stdint.h>', '', f'#define PART_PROFILE_PPM {PPM}',
         '', 'typedef struct {', '    const char *sprite;', '    uint16_t rows;',
         '    const uint8_t *hw2;   // per row from the image top: drawn half-width x 2, in pixels', '} PartProfile;', '',
         'const PartProfile *part_profile_find(const char *sprite);   // NULL if not a part sprite', '', '#endif', '']
    C = ['// Generated by tools/gen_art.py - do not edit.', '#include <string.h>', '#include "part_profile.h"',
         '#include "part_profile_a.inc"', '#include "part_profile_b.inc"', '']
    # The rows go in two included files so that no file is over 400 lines.
    mid = 70
    inc = [[f'// Generated by tools/gen_art.py - do not edit. Included by part_profile.c (profiles k_{a}..k_{b}).']
           for a, b in ((0, mid - 1), (mid, len(parts) - 1))]
    ent = []
    for i, (n, im) in enumerate(parts):
        a = im.convert('RGBA').getchannel('A')
        w, h = im.size
        px_ = a.load()
        vals = []
        for y in range(h):
            xs = [x for x in range(w) if px_[x, y] >= 128]
            v = max(w - 2 * xs[0], 2 * xs[-1] + 2 - w) if xs else 0
            if v > 255:
                raise ValueError(f'{n}: half-width {v / 2} px does not fit the profile table')
            vals.append(v)
        out = inc[0 if i < mid else 1]
        out.append(f'static const uint8_t k_{i}[{h}] = {{')
        for k in range(0, h, 24):
            out.append('    ' + ', '.join(str(v) for v in vals[k:k + 24]) + ',')
        out.append('};')
        ent.append(f'    {{ "{n}", {h}, k_{i} }},')
    C += ['', f'static const PartProfile k_all[{len(parts)}] = {{'] + ent + ['};', '',
          'const PartProfile *part_profile_find(const char *sprite) {',
          '    if (!sprite) return NULL;',
          f'    for (int i = 0; i < {len(parts)}; i++)',
          '        if (strcmp(k_all[i].sprite, sprite) == 0) return &k_all[i];', '    return NULL;', '}', '']
    d = root / 'source' / 'sim'
    (d / 'part_profile.h').open('w', newline='\n').write('\n'.join(H))
    (d / 'part_profile.c').open('w', newline='\n').write('\n'.join(C))
    for tail, out in zip('ab', inc):
        (d / f'part_profile_{tail}.inc').open('w', newline='\n').write('\n'.join(out) + '\n')


def sheet(imgs, path, scale=2, maxw=1500):
    """imgs: list of (name, Image). Each shown on mid-blue and black at scale x."""
    font = ImageFont.load_default()
    cells = []
    for n, im in imgs:
        im2 = im.resize((im.width * scale, im.height * scale), Image.LANCZOS) if scale != 1 else im
        cells.append((n, im2))
    x = y = 6
    rowh = 0
    place = []
    for n, im in cells:
        cw = (im.width + 8) * 2 + 8
        if x + cw > maxw:
            x, y, rowh = 6, y + rowh + 16, 0
        place.append((n, im, x, y))
        x += cw
        rowh = max(rowh, im.height + 8)
    H = y + rowh + 16
    sh = Image.new('RGBA', (maxw, H), (60, 60, 60, 255))
    d = ImageDraw.Draw(sh)
    for n, im, x, y in place:
        bw = im.width + 8
        d.rectangle([x, y, x + bw - 1, y + im.height + 7], fill=(70, 120, 190, 255))
        d.rectangle([x + bw, y, x + 2 * bw - 1, y + im.height + 7], fill=(0, 0, 0, 255))
        sh.alpha_composite(im, (x + 4, y + 4))
        sh.alpha_composite(im, (x + bw + 4, y + 4))
        d.text((x, y + im.height + 8), n[:max(6, bw // 6)], fill=(255, 255, 255, 255), font=font)
    path.parent.mkdir(parents=True, exist_ok=True)
    sh.convert('RGB').save(path)
