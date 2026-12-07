# dual_camera
Simple dual camera test for Allwinner A733 without 3A (two cameras attached)

## Issue
This example code is for testing concurrent use of camera 1 and camera 2 on Orange Pi 3W.

It simply retrieves frames from **Camera 1** and **Camera 2** concurrently, or from each one individually.

## Reproducing the problem
* orange pi 3W with two imx219 sensors attached


        ls -la /dev/video*
        crw-rw-rw- 1 root video 81, 0 Dec  7 19:55 /dev/video0 (Camera 1)
        crw-rw-rw- 1 root video 81, 1 Dec  7 19:55 /dev/video8 (Camera 2)


* Building the code
    1. single camera

            gcc -O2 -DNUM_CAMERAS=1 -o dual_camera dual_camera.c -lm -lpthread -ldl

    2. dual camera

            gcc -O2 -DNUM_CAMERAS=2 -o dual_camera dual_camera.c -lm -lpthread -ldl

* Running single camera (**NUM_CAMERAS=1**)
    
    1. Camera 1

            ./dual_camera /dev/video0
            [Cam 0] Configured /dev/video0: 1920x1080, planes=1
            [Cam 0] Streaming started.
            [Cam 0] Captured frame #30 | buf_idx=1 | bytesused=3133440 | ts=5225.968805
            [Cam 0] Captured frame #60 | buf_idx=3 | bytesused=3133440 | ts=5226.970346
            [Cam 0] Captured frame #90 | buf_idx=1 | bytesused=3133440 | ts=5227.971885

    2. Camera 2

            ./dual_camera /dev/video8
            [Cam 0] Configured /dev/video8: 1920x1080, planes=1
            [Cam 0] Streaming started.
            [Cam 0] Captured frame #30 | buf_idx=1 | bytesused=3133440 | ts=5207.030784
            [Cam 0] Captured frame #60 | buf_idx=3 | bytesused=3133440 | ts=5208.032308
            [Cam 0] Captured frame #90 | buf_idx=1 | bytesused=3133440 | ts=5209.033828

* Running dual cameras simultaneously (**NUM_CAMERAS=2**)
    
    1. Camera 1 and Camera 2

            ./dual_camera
            [Cam 0] Configured /dev/video0: 1920x1080, planes=1
            [Cam 1] Configured /dev/video8: 1920x1080, planes=1
            [Cam 0] Streaming started.
            [Cam 1] Streaming started.
            Timeout waiting for camera frames (check MIPI CSI clock/lanes)
            Done.

## Reproducing with gstreamer

    gst-launch-1.0 -q v4l2src device=/dev/video8 io-mode=dmabuf en-awisp=1 en-largemode=0 do-timestamp=true  ! video/x-raw,format=NV12,width=1920,height=1080,framerate=30/1 ! fakesink v4l2src device=/dev/video0 io-mode=dmabuf en-awisp=1 en-largemode=0 do-timestamp=true  ! video/x-raw,format=NV12,width=1920,height=1080,framerate=30/1 ! kmssink driver-name=sunxi-drm
    [ISP]>>>>>>>>>>>>>>>>>>>> ISP VERSION INFO <<<<<<<<<<<<<<<<<<<
    IPCORE: ISP602
    branch: libisp-dev
    commit: 665dc2e9613716c25abb6b64af145a73b989271e
    date  : Wed Dec 18 15:26:13 2024 +0800
    author: <linjiandao@allwinnertech.com>
    --------------------------------------------------------

    [ISP]video device name is vin_video8
    [AWIspApi]: F:awIspGetIspId, L:104, video8 --> isp0
    [ISP]>>>>>>>>>>>>>>>>>>>> ISP VERSION INFO <<<<<<<<<<<<<<<<<<<
    IPCORE: ISP602
    branch: libisp-dev
    commit: 665dc2e9613716c25abb6b64af145a73b989271e
    date  : Wed Dec 18 15:26:13 2024 +0800
    author: <linjiandao@allwinnertech.com>
    --------------------------------------------------------

    [ISP]tdm_rx device name is sunxi_tdm_rx.0
    [ISP]video device name is vin_video0
    [ISP]open isp device[0] success!
    [AWIspApi]: F:awIspGetIspId, L:104, video0 --> isp0
    [ISP_WARN]VIDIOC_VIN_GET_SENSOR_OTP_INFO return error:Invalid argument
    [ISP]ISP0 OTP Disable
    [ISP]get isp_ctx from /mnt/isp0_1920_1080_1_0_imx219_ctx_saved.bin success!!!
    [ISP_WARN]cannot find imx219_1920_1080_1_0_0 isp config, use imx219_3444_1766_30_0_0 -> [imx219_mipi_isp60]
    [ISP]create isp0 server thread!
    [ISP_ERR]isp_dev_start, line: 717,unable to subscribe to tdm event: Inappropriate ioctl for device (25).
    [ISP_ERR]events_loop, line: 162,isp0 event select timeout
    [ISP_ERR]events_loop, line: 162,isp0 event select timeout
    ^C[ISP]save isp_ctx to /mnt/isp0_1920_1080_1_0_imx219_ctx_saved.bin success, data_len:38872!!!
