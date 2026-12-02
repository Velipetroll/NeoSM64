#!/usr/bin/env python3
import os
import re
import subprocess
import sys

GFX_DECL_RE = re.compile(r'\bGfx\s+([A-Za-z_][A-Za-z0-9_]*)\s*\[')
PAINTING_DECL_RE = re.compile(r'\bstruct\s+Painting\s+([A-Za-z_][A-Za-z0-9_]*)\s*=')


def scan_symbol_names(roots):
    gfx_names = set()
    painting_names = set()
    for root in roots:
        if not os.path.exists(root):
            continue
        for dirpath, _, filenames in os.walk(root):
            for fn in filenames:
                if fn.endswith('.c') or fn.endswith('.inc.c'):
                    path = os.path.join(dirpath, fn)
                    try:
                        with open(path, 'r', encoding='utf-8', errors='ignore') as f:
                            content = f.read()
                        for m in GFX_DECL_RE.finditer(content):
                            gfx_names.add(m.group(1))
                        for m in PAINTING_DECL_RE.finditer(content):
                            painting_names.add(m.group(1))
                    except OSError:
                        pass
    return gfx_names, painting_names


def get_defined_global_symbols(nm_cmd, obj_files):
    defined = set()
    chunk_size = 40
    for i in range(0, len(obj_files), chunk_size):
        chunk = obj_files[i:i + chunk_size]
        proc = subprocess.run(
            [nm_cmd, '-g', '--defined-only'] + chunk,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=True,
        )
        for line in proc.stdout.splitlines():
            parts = line.split()
            if len(parts) >= 3 and parts[-2] in ('R', 'D', 'B', 'C'):
                sym = parts[-1]
                defined.add(sym)
    return defined


DRIVER_TEMPLATE = r'''#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#ifndef _LANGUAGE_C
# define _LANGUAGE_C
#endif
#include <PR/gbi.h>
#include "src/pc/gfx/gfx.h"
#include "src/game/paintings.h"

__EXTERN_DECLS__

typedef struct {
    const char *name;
    const void *ptr;
    bool is_painting;
} SymEntry;

static SymEntry kSymbols[] = {
__SYM_TABLE__
};
static const size_t kNumSymbols = sizeof(kSymbols) / sizeof(kSymbols[0]);

static void init_painting_symbols(void) {
__PAINTING_INIT__
}

typedef struct {
    const void *addr;
    size_t size;
    uint32_t id;
} BlobEntry;

static BlobEntry *sTexBlobs = NULL;
static size_t sTexCount = 0;
static size_t sTexCap = 0;

static uint32_t register_blob(const void *addr, size_t size) {
    if (!addr || size == 0) return UINT32_MAX;
    for (size_t i = 0; i < sTexCount; i++) {
        if (sTexBlobs[i].addr == addr && sTexBlobs[i].size >= size) {
            return sTexBlobs[i].id;
        }
        if (sTexBlobs[i].addr == addr && sTexBlobs[i].size < size) {
            sTexBlobs[i].size = size;
            return sTexBlobs[i].id;
        }
    }
    if (sTexCount == sTexCap) {
        sTexCap = sTexCap ? sTexCap * 2 : 512;
        sTexBlobs = (BlobEntry *)realloc(sTexBlobs, sTexCap * sizeof(BlobEntry));
    }
    uint32_t id = (uint32_t)sTexCount;
    sTexBlobs[sTexCount].addr = addr;
    sTexBlobs[sTexCount].size = size;
    sTexBlobs[sTexCount].id = id;
    sTexCount++;
    return id;
}

static size_t calc_tex_bytes(uint8_t siz, uint16_t w, uint16_t h) {
    size_t pixels = (size_t)w * (size_t)h;
    switch (siz) {
        case G_IM_SIZ_4b:  return (pixels + 1) / 2;
        case G_IM_SIZ_8b:  return pixels;
        case G_IM_SIZ_16b: return pixels * 2;
        case G_IM_SIZ_32b: return pixels * 4;
        default:           return pixels * 2;
    }
}

static size_t calc_pal_bytes(uint8_t siz) {
    return (siz == G_IM_SIZ_4b) ? (16 * 2) : (256 * 2);
}

static void write_mat(FILE *f, const StaticMaterial *m, uint32_t tex_id, uint32_t pal_id, uint32_t tex1_id) {
    fprintf(f, "{0x%08Xu,0x%08Xu,0x%08Xu,0x%08Xu,0x%08Xu,%uu,%uu,%s,",
            m->cc_w0, m->cc_w1, m->geometry_mode, m->other_mode_l, m->other_mode_h,
            (unsigned)m->tex_scale_s, (unsigned)m->tex_scale_t,
            m->tex_on ? "true" : "false");
    if (tex_id != UINT32_MAX) fprintf(f, "sPrebakedBlob_%u,", tex_id);
    else fprintf(f, "NULL,");
    if (pal_id != UINT32_MAX) fprintf(f, "sPrebakedBlob_%u,", pal_id);
    else fprintf(f, "NULL,");
    fprintf(f, "0x%llXu,%uu,%uu,%uu,%uu,%uu,%uu,0x%08Xu,",
            (unsigned long long)m->tex_id_hash,
            (unsigned)m->tex_fmt, (unsigned)m->tex_siz,
            (unsigned)m->tex_width, (unsigned)m->tex_height,
            (unsigned)m->tex_cms, (unsigned)m->tex_cmt,
            m->state_flags);
    fprintf(f, "{%u,%u,%u,%u},{%u,%u,%u,%u},{%u,%u,%u,%u},%u,",
            m->env_color[0], m->env_color[1], m->env_color[2], m->env_color[3],
            m->prim_color[0], m->prim_color[1], m->prim_color[2], m->prim_color[3],
            m->fog_color[0], m->fog_color[1], m->fog_color[2], m->fog_color[3],
            (unsigned)m->num_lights);
    fprintf(f, "{{%d,%d,%d},{%d,%d,%d}},{{%u,%u,%u},{%u,%u,%u}},{%u,%u,%u},0.0f,0.0f,",
            (int)m->light_dirs[0][0], (int)m->light_dirs[0][1], (int)m->light_dirs[0][2],
            (int)m->light_dirs[1][0], (int)m->light_dirs[1][1], (int)m->light_dirs[1][2],
            (unsigned)m->light_cols[0][0], (unsigned)m->light_cols[0][1], (unsigned)m->light_cols[0][2],
            (unsigned)m->light_cols[1][0], (unsigned)m->light_cols[1][1], (unsigned)m->light_cols[1][2],
            (unsigned)m->ambient_col[0], (unsigned)m->ambient_col[1], (unsigned)m->ambient_col[2]);
    if (tex1_id != UINT32_MAX) fprintf(f, "sPrebakedBlob_%u,", tex1_id);
    else fprintf(f, "NULL,");
    fprintf(f, "%uu,%uu,%uu,%uu,%uu,%uu}",
            (unsigned)m->tex1_fmt, (unsigned)m->tex1_siz,
            (unsigned)m->tex1_width, (unsigned)m->tex1_height,
            (unsigned)m->tex1_cms, (unsigned)m->tex1_cmt);
}

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    const char *out_path = argv[1];
    init_painting_symbols();

    StaticMesh *meshes = (StaticMesh *)calloc(kNumSymbols, sizeof(StaticMesh));
    StaticMaterial *trailing = (StaticMaterial *)calloc(kNumSymbols, sizeof(StaticMaterial));
    uint32_t **sub_tex_ids = (uint32_t **)calloc(kNumSymbols, sizeof(uint32_t *));
    uint32_t **sub_pal_ids = (uint32_t **)calloc(kNumSymbols, sizeof(uint32_t *));
    uint32_t **sub_tex1_ids = (uint32_t **)calloc(kNumSymbols, sizeof(uint32_t *));

    for (size_t i = 0; i < kNumSymbols; i++) {
        dl2mesh_bake_ex(kSymbols[i].ptr, &meshes[i], &trailing[i]);
        uint32_t sc = meshes[i].submesh_count;
        if (sc > 0) {
            sub_tex_ids[i] = (uint32_t *)malloc(sc * sizeof(uint32_t));
            sub_pal_ids[i] = (uint32_t *)malloc(sc * sizeof(uint32_t));
            sub_tex1_ids[i] = (uint32_t *)malloc(sc * sizeof(uint32_t));
            for (uint32_t s = 0; s < sc; s++) {
                const StaticMaterial *m = &meshes[i].submeshes[s].material;
                uint32_t tid = UINT32_MAX;
                uint32_t pid = UINT32_MAX;
                uint32_t tid1 = UINT32_MAX;
                if (m->tex_on && m->tex_addr && m->tex_width > 0 && m->tex_height > 0) {
                    tid = register_blob(m->tex_addr, calc_tex_bytes(m->tex_siz, m->tex_width, m->tex_height));
                    if (m->tex_fmt == G_IM_FMT_CI && m->pal_addr) {
                        pid = register_blob(m->pal_addr, calc_pal_bytes(m->tex_siz));
                    }
                }
                if (m->tex_on && m->tex1_addr && m->tex1_width > 0 && m->tex1_height > 0) {
                    tid1 = register_blob(m->tex1_addr, calc_tex_bytes(m->tex1_siz, m->tex1_width, m->tex1_height));
                }
                sub_tex_ids[i][s] = tid;
                sub_pal_ids[i][s] = pid;
                sub_tex1_ids[i][s] = tid1;
            }
        }
    }

    FILE *f = fopen(out_path, "wb");
    if (!f) {
        fprintf(stderr, "Failed to open output %s\n", out_path);
        return 1;
    }

    fprintf(f, "/* Auto-generated at compile time by tools/convert_models.py - DO NOT EDIT */\n");
    fprintf(f, "#include \"src/pc/gfx/gfx.h\"\n");
    fprintf(f, "#include \"src/game/paintings.h\"\n\n");

    for (size_t i = 0; i < kNumSymbols; i++) {
        if (kSymbols[i].is_painting) {
            fprintf(f, "extern struct Painting %s;\n", kSymbols[i].name);
        } else {
            fprintf(f, "extern const uint8_t %s[];\n", kSymbols[i].name);
        }
    }
    fprintf(f, "\n");

    for (size_t b = 0; b < sTexCount; b++) {
        const uint8_t *bytes = (const uint8_t *)sTexBlobs[b].addr;
        size_t sz = sTexBlobs[b].size;
        fprintf(f, "static const uint8_t sPrebakedBlob_%u[%zu] = {", sTexBlobs[b].id, sz);
        for (size_t k = 0; k < sz; k++) {
            fprintf(f, "%u,", (unsigned)bytes[k]);
        }
        fprintf(f, "};\n");
    }
    fprintf(f, "\n");

    for (size_t i = 0; i < kNumSymbols; i++) {
        const StaticMesh *m = &meshes[i];
        if (m->vertex_count > 0) {
            fprintf(f, "static const StaticVertex sVerts_%zu[%u] = {\n", i, m->vertex_count);
            for (uint32_t v = 0; v < m->vertex_count; v++) {
                const StaticVertex *sv = &m->vertices[v];
                fprintf(f, "{{%d,%d,%d},{%d,%d},{%u,%u,%u,%u}},",
                        (int)sv->pos[0], (int)sv->pos[1], (int)sv->pos[2],
                        (int)sv->tc[0], (int)sv->tc[1],
                        (unsigned)sv->cn[0], (unsigned)sv->cn[1], (unsigned)sv->cn[2], (unsigned)sv->cn[3]);
            }
            fprintf(f, "\n};\n");
        }
        if (m->index_count > 0) {
            fprintf(f, "static const uint32_t sIndices_%zu[%u] = {", i, m->index_count);
            for (uint32_t idx = 0; idx < m->index_count; idx++) {
                fprintf(f, "%uu,", m->indices[idx]);
            }
            fprintf(f, "};\n");
        }
        if (m->submesh_count > 0) {
            fprintf(f, "static const StaticSubMesh sSubmeshes_%zu[%u] = {\n", i, m->submesh_count);
            for (uint32_t s = 0; s < m->submesh_count; s++) {
                const StaticSubMesh *sm = &m->submeshes[s];
                fprintf(f, "{%uu,%uu,", sm->index_offset, sm->index_count);
                write_mat(f, &sm->material, sub_tex_ids[i][s], sub_pal_ids[i][s], sub_tex1_ids[i][s]);
                fprintf(f, "},\n");
            }
            fprintf(f, "};\n");
        }
    }

    fprintf(f, "\nPrebakedMeshEntry gPrebakedMeshes[%zu] = {\n", kNumSymbols);
    for (size_t i = 0; i < kNumSymbols; i++) {
        const StaticMesh *m = &meshes[i];
        if (kSymbols[i].is_painting) {
            fprintf(f, "{NULL,{");
        } else {
            fprintf(f, "{(const void *)%s,{", kSymbols[i].name);
        }
        if (m->vertex_count > 0) fprintf(f, "(StaticVertex *)sVerts_%zu,%uu,", i, m->vertex_count);
        else fprintf(f, "NULL,0u,");
        if (m->index_count > 0) fprintf(f, "(uint32_t *)sIndices_%zu,%uu,", i, m->index_count);
        else fprintf(f, "NULL,0u,");
        if (m->submesh_count > 0) fprintf(f, "(StaticSubMesh *)sSubmeshes_%zu,%uu,", i, m->submesh_count);
        else fprintf(f, "NULL,0u,");
        fprintf(f, "{%.6ff,%.6ff,%.6ff},%.6ff},",
                m->bounds_center[0], m->bounds_center[1], m->bounds_center[2], m->bounds_radius);
        write_mat(f, &trailing[i], UINT32_MAX, UINT32_MAX, UINT32_MAX);
        fprintf(f, "},\n");
    }
    fprintf(f, "};\n");
    fprintf(f, "const uint32_t gPrebakedMeshCount = %zuu;\n", kNumSymbols);
    fprintf(f, "void gfx_fixup_prebaked_meshes(void) {\n");
    for (size_t i = 0; i < kNumSymbols; i++) {
        if (kSymbols[i].is_painting) {
            fprintf(f, "    gPrebakedMeshes[%zu].dl_ptr = (const void *)%s.normalDisplayList;\n",
                    i, kSymbols[i].name);
        }
    }
    fprintf(f, "}\n");

    fclose(f);
    printf("[convert_models] Baked %zu Display Lists and %zu unique texture/palette blobs into %s\n",
           kNumSymbols, sTexCount, out_path);
    return 0;
}
'''


def main():
    if len(sys.argv) < 5:
        print("Usage: convert_models.py <cc> <nm> <out.c> <obj1.o> [obj2.o ...]", file=sys.stderr)
        sys.exit(1)

    cc_cmd = sys.argv[1]
    nm_cmd = sys.argv[2]
    out_c = sys.argv[3]
    obj_files = [o for o in sys.argv[4:] if o.endswith('.o') and not o.endswith('_geo.o')]

    out_dir = os.path.dirname(out_c)
    os.makedirs(out_dir, exist_ok=True)

    gfx_names, painting_names = scan_symbol_names(['actors', 'levels', 'bin'])
    defined_syms = get_defined_global_symbols(nm_cmd, obj_files)
    dl_syms = sorted(gfx_names.intersection(defined_syms))
    painting_syms = sorted(painting_names.intersection(defined_syms))

    extern_decls = '\n'.join(
        [f'extern const Gfx {s}[];' for s in dl_syms] +
        [f'extern struct Painting {s};' for s in painting_syms]
    )
    sym_table = '\n'.join(
        [f'    {{"{s}", (const void *){s}, false}},' for s in dl_syms] +
        [f'    {{"{s}", NULL, true}},' for s in painting_syms]
    )
    painting_init = '\n'.join(
        f'    kSymbols[{len(dl_syms) + idx}].ptr = (const void *){s}.normalDisplayList;'
        for idx, s in enumerate(painting_syms)
    )

    driver_c = os.path.join(out_dir, 'baker_driver_tmp.c')
    baker_exe = os.path.join(out_dir, 'model_baker_tmp.exe')

    code = (
        DRIVER_TEMPLATE
        .replace('__EXTERN_DECLS__', extern_decls)
        .replace('__SYM_TABLE__', sym_table)
        .replace('__PAINTING_INIT__', painting_init)
    )
    with open(driver_c, 'w', encoding='utf-8') as f:
        f.write(code)

    compile_cmd = [
        cc_cmd, '-O2',
        '-I.', '-Iinclude', f'-I{os.path.dirname(out_dir)}', f'-I{os.path.dirname(out_dir)}/include', '-Isrc',
        '-DVERSION_US', '-DNON_MATCHING', '-DAVOID_UB', '-DF3DEX_GBI_2E', '-D_LANGUAGE_C',
        driver_c, 'tools/dl2mesh_baker.c'
    ] + obj_files + ['-o', baker_exe, '-lm']

    subprocess.run(compile_cmd, check=True)
    subprocess.run([os.path.abspath(baker_exe), out_c], check=True)

    for tmp in (driver_c, baker_exe):
        try:
            os.remove(tmp)
        except OSError:
            pass


if __name__ == '__main__':
    main()
