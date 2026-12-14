// Minimal DRM probe for the Mi 6 mainline chapter-1 PoC.
// Lists connectors/modes, allocates a dumb buffer, fills a visible gradient
// and does a legacy SetCrtc on the first connected connector with a mode.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

static const char *conn_status_name(int s)
{
    switch (s) {
    case DRM_MODE_CONNECTED: return "CONNECTED";
    case DRM_MODE_DISCONNECTED: return "DISCONNECTED";
    case DRM_MODE_UNKNOWNCONNECTION: return "UNKNOWN";
    default: return "?";
    }
}

static int probe_one(const char *path, int hold);

int main(int argc, char **argv)
{
    int hold = argc > 1 ? atoi(argv[1]) : 10;
    if (hold <= 0)
        hold = 10;
    if (argc > 2)
        return probe_one(argv[2], hold);
    int last_err = 1;
    for (int i = 0; i < 10; i++) {
        char path[64];
        snprintf(path, sizeof(path), "/dev/dri/card%d", i);
        if (access(path, F_OK) != 0)
            continue;
        int r = probe_one(path, hold);
        if (r == 0)
            return 0;
        last_err = (r == -2) ? last_err : r;
    }
    fprintf(stderr, "drmprobe: no usable DRM card/connector found\n");
    return last_err;
}

static int probe_one(const char *path, int hold)
{
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "open %s: %s\n", path, strerror(errno));
        return 1;
    }
    printf("=== probing %s ===\n", path);

    drmVersionPtr ver = drmGetVersion(fd);
    if (ver) {
        printf("DRM: %s %d.%d.%d\n", ver->name, ver->version_major,
               ver->version_minor, ver->version_patchlevel);
        drmFreeVersion(ver);
    }

    drmModeRes *res = drmModeGetResources(fd);
    if (!res) {
        fprintf(stderr, "drmModeGetResources: %s\n", strerror(errno));
        return 1;
    }
    printf("resources: crtcs=%d connectors=%d encoders=%d fbs=%d width=[%d,%d] height=[%d,%d]\n",
           res->count_crtcs, res->count_connectors, res->count_encoders,
           res->count_fbs, res->min_width, res->max_width,
           res->min_height, res->max_height);

    int chosen_conn = -1, chosen_crtc = -1, fallback_conn = -1, fallback_crtc = -1;
    drmModeModeInfo chosen_mode, fallback_mode;
    memset(&chosen_mode, 0, sizeof(chosen_mode));
    memset(&fallback_mode, 0, sizeof(fallback_mode));

    for (int i = 0; i < res->count_connectors; i++) {
        drmModeConnector *conn = drmModeGetConnector(fd, res->connectors[i]);
        if (!conn)
            continue;
        printf("connector %u: type=%d status=%s modes=%d encoder=%u\n",
               conn->connector_id, conn->connector_type,
               conn_status_name(conn->connection), conn->count_modes,
               conn->encoder_id);
        for (int m = 0; m < conn->count_modes; m++) {
            drmModeModeInfo *mi = &conn->modes[m];
            printf("  mode[%d] %s %dx%d@%d clock=%d hsync=%d,%d,%d vsync=%d,%d,%d flags=0x%x type=0x%x\n",
                   m, mi->name, mi->hdisplay, mi->vdisplay, mi->vrefresh,
                   mi->clock, mi->hsync_start, mi->hsync_end, mi->htotal,
                   mi->vsync_start, mi->vsync_end, mi->vtotal, mi->flags,
                   mi->type);
        }
        if (conn->count_modes > 0) {
            int crtc = -1;
            if (conn->encoder_id) {
                drmModeEncoder *enc = drmModeGetEncoder(fd, conn->encoder_id);
                if (enc) {
                    for (int c = 0; c < res->count_crtcs; c++) {
                        if (res->crtcs[c] == enc->crtc_id) {
                            crtc = enc->crtc_id;
                            break;
                        }
                    }
                    drmModeFreeEncoder(enc);
                }
            }
            if (crtc < 0) {
                for (int c = 0; c < res->count_crtcs && crtc < 0; c++) {
                    int used = 0;
                    for (int j = 0; j < res->count_connectors; j++) {
                        if (j == i)
                            continue;
                        drmModeConnector *oc = drmModeGetConnector(fd, res->connectors[j]);
                        if (!oc)
                            continue;
                        if (oc->encoder_id) {
                            drmModeEncoder *oe = drmModeGetEncoder(fd, oc->encoder_id);
                            if (oe) {
                                if (oe->crtc_id == res->crtcs[c])
                                    used = 1;
                                drmModeFreeEncoder(oe);
                            }
                        }
                        drmModeFreeConnector(oc);
                    }
                    if (!used) {
                        crtc = res->crtcs[c];
                        break;
                    }
                }
            }
            if (crtc < 0 && res->count_crtcs > 0)
                crtc = res->crtcs[0];
            if (crtc < 0)
                goto next_conn;
            int mode_idx = 0;
            for (int m = 0; m < conn->count_modes; m++) {
                if (conn->modes[m].type & DRM_MODE_TYPE_PREFERRED) {
                    mode_idx = m;
                    break;
                }
                if (conn->modes[m].hdisplay == 1080 && conn->modes[m].vdisplay == 1920)
                    mode_idx = m;
            }
            if (conn->connection == DRM_MODE_CONNECTED && chosen_conn < 0) {
                chosen_conn = conn->connector_id;
                chosen_crtc = crtc;
                chosen_mode = conn->modes[mode_idx];
            } else if (conn->connection != DRM_MODE_CONNECTED && fallback_conn < 0) {
                fallback_conn = conn->connector_id;
                fallback_crtc = crtc;
                fallback_mode = conn->modes[mode_idx];
            }
        }
next_conn:
        drmModeFreeConnector(conn);
    }

    if (chosen_conn < 0 && fallback_conn >= 0) {
        printf("no CONNECTED connector with modes; trying fallback connector %d\n",
               fallback_conn);
        chosen_conn = fallback_conn;
        chosen_crtc = fallback_crtc;
        chosen_mode = fallback_mode;
    }
    if (chosen_conn < 0) {
        fprintf(stderr, "no connector with modes on %s\n", path);
        return -2;
    }

    uint32_t width = chosen_mode.hdisplay, height = chosen_mode.vdisplay;
    printf("chosen connector=%d crtc=%d mode=%s %ux%u@%d\n",
           chosen_conn, chosen_crtc, chosen_mode.name, width, height,
           chosen_mode.vrefresh);

    uint32_t pitch = 0, handle = 0, fb_id = 0;
    uint64_t size = 0;
    int ret = drmModeCreateDumbBuffer(fd, width, height, 32, 0, &handle, &pitch, &size);
    if (ret) {
        fprintf(stderr, "drmModeCreateDumbBuffer(%ux%u): %s\n", width, height,
                strerror(errno));
        return 3;
    }
    printf("dumb buffer: handle=%u pitch=%u size=%llu\n", handle, pitch,
           (unsigned long long)size);

    ret = drmModeAddFB(fd, width, height, 24, 32, pitch, handle, &fb_id);
    if (ret) {
        fprintf(stderr, "drmModeAddFB: %s\n", strerror(errno));
        return 3;
    }

    uint64_t map_offset = 0;
    ret = drmModeMapDumbBuffer(fd, handle, &map_offset);
    if (ret) {
        fprintf(stderr, "drmModeMapDumbBuffer: %s\n", strerror(errno));
        return 3;
    }
    void *map = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED,
                     fd, (off_t)map_offset);
    if (map == MAP_FAILED) {
        fprintf(stderr, "mmap dumb buffer: %s\n", strerror(errno));
        return 3;
    }
    uint32_t *px = map;
    uint32_t stride = pitch / 4;
    for (uint32_t y = 0; y < height; y++) {
        for (uint32_t x = 0; x < width; x++) {
            uint32_t r = (x * 255u) / (width > 1 ? width - 1 : 1);
            uint32_t g = (y * 255u) / (height > 1 ? height - 1 : 1);
            px[y * stride + x] = 0xff000000u | (r << 16) | (g << 8) | 0x80u;
        }
    }

    uint32_t conns[1] = { (uint32_t)chosen_conn };
    ret = drmModeSetCrtc(fd, (uint32_t)chosen_crtc, fb_id, 0, 0, conns, 1,
                         &chosen_mode);
    if (ret) {
        fprintf(stderr, "drmModeSetCrtc: %s\n", strerror(errno));
        return 4;
    }
    printf("SetCrtc OK: gradient displayed for %d s\n", hold);
    fflush(stdout);
    sleep(hold);
    return 0;
}
