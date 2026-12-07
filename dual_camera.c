#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#ifndef NUM_CAMERAS
#define NUM_CAMERAS 1
#endif
#define BUFFER_COUNT 4
#define WIDTH        1920
#define HEIGHT       1080
#define PIXEL_FORMAT V4L2_PIX_FMT_NV12
#define MAX_PLANES   2

struct buffer_info
{
    void *start[MAX_PLANES];
    size_t length[MAX_PLANES];
};

struct camera_ctx
{
    const char *dev_name;
    int fd;
    int id;
    uint32_t num_planes;
    uint32_t frame_count;
    struct buffer_info buffers[BUFFER_COUNT];
};

/* Helper wrapper for ioctl to handle EINTR */
static int xioctl(int fd, unsigned long request, void *arg)
{
    int r;
    do {
        r = ioctl(fd, request, arg);
    } while (r == -1 && errno == EINTR);
    return r;
}

static int init_camera(struct camera_ctx *cam)
{
    struct v4l2_capability cap;
    struct v4l2_input inp;
    struct v4l2_format fmt;
    struct v4l2_requestbuffers req;

    cam->fd = open(cam->dev_name, O_RDWR | O_NONBLOCK, 0);
    if (cam->fd < 0) {
        perror("Failed to open video device");
        return -1;
    }

    /* 1. Verify Multi-Planar Capture Capability (Required by Allwinner sunxi-vin) */
    if (xioctl(cam->fd, VIDIOC_QUERYCAP, &cap) < 0) {
        perror("VIDIOC_QUERYCAP");
        return -1;
    }
    if (!(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE_MPLANE)) {
        fprintf(stderr, "[Cam %d] Device does not support V4L2_CAP_VIDEO_CAPTURE_MPLANE\n", cam->id);
        return -1;
    }

    /* 2. Select Video Input (Triggers sunxi-vin ISP & Sensor Power-On) */
    memset(&inp, 0, sizeof(inp));
    inp.index = 0;
    if (xioctl(cam->fd, VIDIOC_S_INPUT, &inp) < 0) {
        perror("VIDIOC_S_INPUT");
        return -1;
    }

    /* 3. Set Multi-Planar Format (ISP Output: NV12) */
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    fmt.fmt.pix_mp.width = WIDTH;
    fmt.fmt.pix_mp.height = HEIGHT;
    fmt.fmt.pix_mp.pixelformat = PIXEL_FORMAT;
    fmt.fmt.pix_mp.field = V4L2_FIELD_NONE;

    if (xioctl(cam->fd, VIDIOC_S_FMT, &fmt) < 0) {
        perror("VIDIOC_S_FMT");
        return -1;
    }

    cam->num_planes = fmt.fmt.pix_mp.num_planes;
    printf("[Cam %d] Configured %s: %dx%d, planes=%u\n",
           cam->id, cam->dev_name, fmt.fmt.pix_mp.width, fmt.fmt.pix_mp.height, cam->num_planes);

    /* 4. Request MMAP Buffers */
    memset(&req, 0, sizeof(req));
    req.count = BUFFER_COUNT;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    req.memory = V4L2_MEMORY_MMAP;

    if (xioctl(cam->fd, VIDIOC_REQBUFS, &req) < 0) {
        perror("VIDIOC_REQBUFS");
        return -1;
    }

    /* 5. Query & Memory-Map Each Plane, then Enqueue */
    for (uint32_t i = 0; i < req.count; i++) {
        struct v4l2_buffer buf;
        struct v4l2_plane planes[MAX_PLANES];

        memset(&buf, 0, sizeof(buf));
        memset(planes, 0, sizeof(planes));

        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;
        buf.m.planes = planes;
        buf.length = cam->num_planes;

        if (xioctl(cam->fd, VIDIOC_QUERYBUF, &buf) < 0) {
            perror("VIDIOC_QUERYBUF");
            return -1;
        }

        for (uint32_t p = 0; p < cam->num_planes; p++) {
            cam->buffers[i].length[p] = buf.m.planes[p].length;
            cam->buffers[i].start[p] = mmap(NULL,
                                            buf.m.planes[p].length,
                                            PROT_READ | PROT_WRITE,
                                            MAP_SHARED,
                                            cam->fd,
                                            buf.m.planes[p].m.mem_offset);
            if (cam->buffers[i].start[p] == MAP_FAILED) {
                perror("mmap");
                return -1;
            }
        }

        if (xioctl(cam->fd, VIDIOC_QBUF, &buf) < 0) {
            perror("VIDIOC_QBUF");
            return -1;
        }
    }

    return 0;
}

static int start_stream(struct camera_ctx *cam)
{
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (xioctl(cam->fd, VIDIOC_STREAMON, &type) < 0) {
        perror("VIDIOC_STREAMON");
        return -1;
    }
    printf("[Cam %d] Streaming started.\n", cam->id);
    return 0;
}

static int process_frame(struct camera_ctx *cam)
{
    struct v4l2_buffer buf;
    struct v4l2_plane planes[MAX_PLANES];

    memset(&buf, 0, sizeof(buf));
    memset(planes, 0, sizeof(planes));

    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    buf.memory = V4L2_MEMORY_MMAP;
    buf.m.planes = planes;
    buf.length = cam->num_planes;

    if (xioctl(cam->fd, VIDIOC_DQBUF, &buf) < 0) {
        if (errno == EAGAIN)
            return 0;
        perror("VIDIOC_DQBUF");
        return -1;
    }

    cam->frame_count++;

    /*
     * Frame data access:
     * - If num_planes == 1 (contiguous NV12):
     *     Y plane  = (uint8_t *)cam->buffers[buf.index].start[0]
     *     UV plane = Y plane + (WIDTH * HEIGHT)
     * - If num_planes == 2 (non-contiguous NV12M):
     *     Y plane  = (uint8_t *)cam->buffers[buf.index].start[0]
     *     UV plane = (uint8_t *)cam->buffers[buf.index].start[1]
     */
    if (cam->frame_count % 30 == 0) {
        printf("[Cam %d] Captured frame #%u | buf_idx=%u | bytesused=%u | ts=%ld.%06ld\n",
               cam->id,
               cam->frame_count,
               buf.index,
               buf.m.planes[0].bytesused,
               buf.timestamp.tv_sec,
               buf.timestamp.tv_usec);
    }

    /* Re-queue buffer back to the ISP DMA engine */
    if (xioctl(cam->fd, VIDIOC_QBUF, &buf) < 0) {
        perror("VIDIOC_QBUF");
        return -1;
    }

    return 0;
}

static void cleanup_camera(struct camera_ctx *cam)
{
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (cam->fd >= 0) {
        xioctl(cam->fd, VIDIOC_STREAMOFF, &type);
        for (int i = 0; i < BUFFER_COUNT; i++) {
            for (uint32_t p = 0; p < cam->num_planes; p++) {
                if (cam->buffers[i].start[p] && cam->buffers[i].start[p] != MAP_FAILED) {
                    munmap(cam->buffers[i].start[p], cam->buffers[i].length[p]);
                }
            }
        }
        close(cam->fd);
    }
}

int main(int argc, char **argv)
{
    struct camera_ctx cams[NUM_CAMERAS] =
    {
        { .dev_name = (argc > 1) ? argv[1] : "/dev/video0", .fd = -1, .id = 0 },
#if NUM_CAMERAS == 2
        { .dev_name = (argc > 2) ? argv[2] : "/dev/video8", .fd = -1, .id = 1 }
#endif
    };

    struct pollfd pfds[NUM_CAMERAS];
    const uint32_t target_frames = 300;

    /* Initialize and start both ISP pipelines */
    for (int i = 0; i < NUM_CAMERAS; i++) {
        if (init_camera(&cams[i]) < 0)
            goto exit_cleanup;
    }
    for (int i = 0; i < NUM_CAMERAS; i++) {
        if (start_stream(&cams[i]) < 0)
            goto exit_cleanup;
        pfds[i].fd = cams[i].fd;
        pfds[i].events = POLLIN;
    }

    /* Concurrent event-driven capture loop */
    while (cams[0].frame_count < target_frames || cams[1].frame_count < target_frames) {
        int ret = poll(pfds, NUM_CAMERAS, 2000); /* 2000ms timeout */
        if (ret < 0) {
            if (errno == EINTR)
                continue;
            perror("poll");
            break;
        }
        if (ret == 0) {
            fprintf(stderr, "Timeout waiting for camera frames (check MIPI CSI clock/lanes)\n");
            break;
        }

        for (int i = 0; i < NUM_CAMERAS; i++) {
            if (pfds[i].revents & POLLIN) {
                if (process_frame(&cams[i]) < 0)
                    goto exit_cleanup;
            }
        }
    }

exit_cleanup:
    for (int i = 0; i < NUM_CAMERAS; i++) {
        cleanup_camera(&cams[i]);
    }
    printf("Done.\n");
    return 0;
}
